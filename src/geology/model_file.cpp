#include "viewer/geology/model.hpp"

#include <sqlite3.h>

#include <cmath>
#include <cstring>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

namespace viewer::geology {
namespace {

static_assert(sizeof(double) == sizeof(std::uint64_t), "Point data storage requires 64-bit doubles.");

constexpr int kApplicationId = 0x5647454F;
constexpr int kSchemaVersion = 2;

std::runtime_error databaseError(sqlite3* database, const std::string& operation) {
    return std::runtime_error(operation + ": " + sqlite3_errmsg(database));
}

void checkResult(sqlite3* database, int result, const std::string& operation) {
    if (result != SQLITE_OK) {
        throw databaseError(database, operation);
    }
}

class Database {
public:
    Database(const std::filesystem::path& path, int flags) {
        const std::string filename = path.u8string();
        const int result = sqlite3_open_v2(filename.c_str(), &handle_, flags, nullptr);
        if (result != SQLITE_OK) {
            const std::string message = handle_ != nullptr
                ? sqlite3_errmsg(handle_)
                : sqlite3_errstr(result);
            if (handle_ != nullptr) {
                sqlite3_close_v2(handle_);
                handle_ = nullptr;
            }
            const char* access = (flags & SQLITE_OPEN_READONLY) != 0 ? "read" : "write";
            throw std::runtime_error("Unable to open model file for " + std::string(access) +
                " at '" + filename + "': " + message);
        }
        sqlite3_busy_timeout(handle_, 5000);
    }

    ~Database() {
        if (handle_ != nullptr) {
            sqlite3_close_v2(handle_);
        }
    }

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    sqlite3* get() const noexcept {
        return handle_;
    }

    void execute(const char* sql) const {
        char* errorMessage = nullptr;
        const int result = sqlite3_exec(handle_, sql, nullptr, nullptr, &errorMessage);
        if (result != SQLITE_OK) {
            const std::string message = errorMessage != nullptr
                ? errorMessage
                : sqlite3_errmsg(handle_);
            sqlite3_free(errorMessage);
            throw std::runtime_error("SQLite command failed: " + message);
        }
    }

private:
    sqlite3* handle_ = nullptr;
};

class Statement {
public:
    Statement(Database& database, const char* sql)
        : database_(database.get()) {
        checkResult(database_, sqlite3_prepare_v2(database_, sql, -1, &statement_, nullptr),
            "Unable to prepare SQLite statement");
    }

    ~Statement() {
        if (statement_ != nullptr) {
            sqlite3_finalize(statement_);
        }
    }

    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    void bindInt(int index, int value) {
        checkResult(database_, sqlite3_bind_int(statement_, index, value), "Unable to bind integer");
    }

    void bindInt64(int index, std::int64_t value) {
        checkResult(database_, sqlite3_bind_int64(statement_, index, value), "Unable to bind integer");
    }

    void bindDouble(int index, double value) {
        checkResult(database_, sqlite3_bind_double(statement_, index, value), "Unable to bind number");
    }

    void bindText(int index, const std::string& value) {
        if (value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
            throw std::runtime_error("Text value exceeds SQLite's maximum string size.");
        }
        checkResult(database_, sqlite3_bind_text(
            statement_, index, value.data(), static_cast<int>(value.size()), SQLITE_TRANSIENT),
            "Unable to bind text");
    }

    void bindBlob(int index, const std::vector<unsigned char>& value) {
        if (value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
            throw std::runtime_error("Cell connectivity exceeds SQLite's maximum blob size.");
        }
        const void* data = value.empty() ? nullptr : value.data();
        checkResult(database_, sqlite3_bind_blob(
            statement_, index, data, static_cast<int>(value.size()), SQLITE_TRANSIENT),
            "Unable to bind blob");
    }

    void bindNull(int index) {
        checkResult(database_, sqlite3_bind_null(statement_, index), "Unable to bind null");
    }

    void execute() {
        const int result = sqlite3_step(statement_);
        if (result != SQLITE_DONE) {
            throw databaseError(database_, "Unable to execute SQLite statement");
        }
        checkResult(database_, sqlite3_reset(statement_), "Unable to reset SQLite statement");
        checkResult(database_, sqlite3_clear_bindings(statement_), "Unable to clear SQLite bindings");
    }

    bool next() {
        const int result = sqlite3_step(statement_);
        if (result == SQLITE_ROW) {
            return true;
        }
        if (result == SQLITE_DONE) {
            return false;
        }
        throw databaseError(database_, "Unable to read SQLite row");
    }

    int columnInt(int index) const {
        return sqlite3_column_int(statement_, index);
    }

    std::int64_t columnInt64(int index) const {
        return sqlite3_column_int64(statement_, index);
    }

    double columnDouble(int index) const {
        return sqlite3_column_double(statement_, index);
    }

    int columnType(int index) const {
        return sqlite3_column_type(statement_, index);
    }

    std::string columnText(int index) const {
        const auto* text = sqlite3_column_text(statement_, index);
        const int length = sqlite3_column_bytes(statement_, index);
        if (text == nullptr || length == 0) {
            return {};
        }
        return std::string(reinterpret_cast<const char*>(text), static_cast<std::size_t>(length));
    }

    std::vector<unsigned char> columnBlob(int index) const {
        const auto* blob = static_cast<const unsigned char*>(sqlite3_column_blob(statement_, index));
        const int length = sqlite3_column_bytes(statement_, index);
        if (length == 0) {
            return {};
        }
        if (blob == nullptr) {
            throw std::runtime_error("Model file contains an invalid connectivity blob.");
        }
        return std::vector<unsigned char>(blob, blob + length);
    }

private:
    sqlite3* database_;
    sqlite3_stmt* statement_ = nullptr;
};

class Transaction {
public:
    explicit Transaction(Database& database)
        : database_(database) {
        database_.execute("BEGIN IMMEDIATE");
    }

    ~Transaction() {
        if (!committed_) {
            sqlite3_exec(database_.get(), "ROLLBACK", nullptr, nullptr, nullptr);
        }
    }

    void commit() {
        database_.execute("COMMIT");
        committed_ = true;
    }

private:
    Database& database_;
    bool committed_ = false;
};

std::int64_t sqlInteger(std::uint64_t value) {
    if (value > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        throw std::runtime_error("Model index exceeds SQLite's integer range.");
    }
    return static_cast<std::int64_t>(value);
}

int cellArity(CellType type) {
    switch (type) {
    case CellType::Triangle:
        return 3;
    case CellType::Quadrilateral:
    case CellType::Tetrahedron:
        return 4;
    case CellType::Hexahedron:
        return 8;
    case CellType::Wedge:
        return 6;
    case CellType::Pyramid:
        return 5;
    }
    return 0;
}

void validateProperties(const Properties& properties, const std::string& owner) {
    for (const auto& property : properties) {
        if (property.first.empty() || property.first.find('\0') != std::string::npos) {
            throw std::invalid_argument(owner + " contains an empty or invalid property key.");
        }
        if (const auto* number = std::get_if<double>(&property.second)) {
            if (!std::isfinite(*number)) {
                throw std::invalid_argument(owner + " contains a non-finite property value.");
            }
        }
        if (const auto* text = std::get_if<std::string>(&property.second)) {
            if (text->find('\0') != std::string::npos) {
                throw std::invalid_argument(owner + " contains a text property with a null character.");
            }
        }
    }
}

void bindPropertyValue(Statement& statement, int typeIndex, const PropertyValue& value) {
    if (const auto* boolean = std::get_if<bool>(&value)) {
        statement.bindInt(typeIndex, 0);
        statement.bindNull(typeIndex + 1);
        statement.bindInt(typeIndex + 2, *boolean ? 1 : 0);
        statement.bindNull(typeIndex + 3);
    } else if (const auto* integer = std::get_if<std::int64_t>(&value)) {
        statement.bindInt(typeIndex, 1);
        statement.bindNull(typeIndex + 1);
        statement.bindInt64(typeIndex + 2, *integer);
        statement.bindNull(typeIndex + 3);
    } else if (const auto* number = std::get_if<double>(&value)) {
        statement.bindInt(typeIndex, 2);
        statement.bindNull(typeIndex + 1);
        statement.bindNull(typeIndex + 2);
        statement.bindDouble(typeIndex + 3, *number);
    } else {
        statement.bindInt(typeIndex, 3);
        statement.bindText(typeIndex + 1, std::get<std::string>(value));
        statement.bindNull(typeIndex + 2);
        statement.bindNull(typeIndex + 3);
    }
}

void insertProperties(
    Database& database,
    const Properties& properties,
    const char* sql,
    std::int64_t ownerId = -1,
    std::int64_t secondOwnerId = -1) {
    Statement statement(database, sql);
    const bool hasOwner = ownerId >= 0;
    const bool hasSecondOwner = secondOwnerId >= 0;
    for (const auto& property : properties) {
        const int keyIndex = hasSecondOwner ? 3 : (hasOwner ? 2 : 1);
        if (hasOwner) {
            statement.bindInt64(1, ownerId);
        }
        if (hasSecondOwner) {
            statement.bindInt64(2, secondOwnerId);
        }
        statement.bindText(keyIndex, property.first);
        bindPropertyValue(statement, keyIndex + 1, property.second);
        statement.execute();
    }
}

PropertyValue readPropertyValue(const Statement& statement, int typeIndex) {
    switch (statement.columnInt(typeIndex)) {
    case 0: {
        const std::int64_t value = statement.columnInt64(typeIndex + 2);
        if (value != 0 && value != 1) {
            throw std::runtime_error("Model file contains an invalid boolean property.");
        }
        return value != 0;
    }
    case 1:
        return statement.columnInt64(typeIndex + 2);
    case 2:
        return statement.columnDouble(typeIndex + 3);
    case 3:
        return statement.columnText(typeIndex + 1);
    default:
        throw std::runtime_error("Model file contains an unknown property type.");
    }
}

Properties readProperties(
    Database& database,
    const char* sql,
    std::int64_t ownerId = -1,
    std::int64_t secondOwnerId = -1) {
    Statement statement(database, sql);
    if (ownerId >= 0) {
        statement.bindInt64(1, ownerId);
    }
    if (secondOwnerId >= 0) {
        statement.bindInt64(2, secondOwnerId);
    }
    Properties properties;
    while (statement.next()) {
        const std::string key = statement.columnText(0);
        if (!properties.emplace(key, readPropertyValue(statement, 1)).second) {
            throw std::runtime_error("Model file contains a duplicate property key.");
        }
    }
    return properties;
}

std::vector<unsigned char> encodeConnectivity(const std::vector<std::uint64_t>& indices) {
    if (indices.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()) / sizeof(std::uint64_t)) {
        throw std::runtime_error("Cell connectivity exceeds SQLite's maximum blob size.");
    }
    std::vector<unsigned char> bytes;
    bytes.reserve(indices.size() * sizeof(std::uint64_t));
    for (const std::uint64_t index : indices) {
        for (unsigned int shift = 0; shift < 64; shift += 8) {
            bytes.push_back(static_cast<unsigned char>((index >> shift) & 0xFF));
        }
    }
    return bytes;
}

std::vector<std::uint64_t> decodeConnectivity(const std::vector<unsigned char>& bytes) {
    if (bytes.size() % sizeof(std::uint64_t) != 0) {
        throw std::runtime_error("Model file contains malformed cell connectivity.");
    }
    std::vector<std::uint64_t> indices;
    indices.reserve(bytes.size() / sizeof(std::uint64_t));
    for (std::size_t offset = 0; offset < bytes.size(); offset += sizeof(std::uint64_t)) {
        std::uint64_t index = 0;
        for (unsigned int byte = 0; byte < sizeof(std::uint64_t); ++byte) {
            index |= static_cast<std::uint64_t>(bytes[offset + byte]) << (byte * 8);
        }
        indices.push_back(index);
    }
    return indices;
}

std::vector<unsigned char> encodePointDataValues(const PointDataArray& array) {
    if (array.values.size() >
        static_cast<std::size_t>(std::numeric_limits<int>::max()) / sizeof(std::uint64_t)) {
        throw std::runtime_error("Point data values exceed SQLite's maximum blob size.");
    }

    std::vector<unsigned char> bytes;
    bytes.reserve(array.values.size() * sizeof(std::uint64_t));
    for (const PointDataValue& value : array.values) {
        std::uint64_t bits = 0;
        if (const auto* integer = std::get_if<std::int64_t>(&value)) {
            std::memcpy(&bits, integer, sizeof(bits));
        } else {
            const double number = std::get<double>(value);
            std::memcpy(&bits, &number, sizeof(bits));
        }
        for (unsigned int shift = 0; shift < 64; shift += 8) {
            bytes.push_back(static_cast<unsigned char>((bits >> shift) & 0xFF));
        }
    }
    return bytes;
}

std::vector<PointDataValue> decodePointDataValues(
    const std::vector<unsigned char>& bytes,
    bool integerValues,
    std::size_t vertexCount,
    std::size_t componentCount) {
    if (componentCount == 0 ||
        (vertexCount != 0 &&
            componentCount > std::numeric_limits<std::size_t>::max() / vertexCount)) {
        throw std::runtime_error("VGEO file contains an invalid point data component count.");
    }
    const std::size_t valueCount = vertexCount * componentCount;
    if (valueCount > std::numeric_limits<std::size_t>::max() / sizeof(std::uint64_t) ||
        bytes.size() != valueCount * sizeof(std::uint64_t)) {
        throw std::runtime_error("VGEO file contains malformed point data values.");
    }

    std::vector<PointDataValue> values;
    values.reserve(valueCount);
    for (std::size_t offset = 0; offset < bytes.size(); offset += sizeof(std::uint64_t)) {
        std::uint64_t bits = 0;
        for (unsigned int byte = 0; byte < sizeof(std::uint64_t); ++byte) {
            bits |= static_cast<std::uint64_t>(bytes[offset + byte]) << (byte * 8);
        }
        if (integerValues) {
            std::int64_t value = 0;
            std::memcpy(&value, &bits, sizeof(value));
            values.emplace_back(value);
        } else {
            double value = 0.0;
            std::memcpy(&value, &bits, sizeof(value));
            values.emplace_back(value);
        }
    }
    return values;
}

bool isValidCellType(int type) {
    return type >= static_cast<int>(CellType::Triangle) &&
        type <= static_cast<int>(CellType::Pyramid);
}

int verifyFile(Database& database, bool allowNewFile) {
    int applicationId = 0;
    {
        Statement identity(database, "PRAGMA application_id");
        if (!identity.next()) {
            throw std::runtime_error("Unable to read VGEO file identity.");
        }
        applicationId = identity.columnInt(0);
    }

    int schemaVersion = 0;
    {
        Statement version(database, "PRAGMA user_version");
        if (!version.next()) {
            throw std::runtime_error("Unable to read VGEO schema version.");
        }
        schemaVersion = version.columnInt(0);
    }

    if (applicationId == kApplicationId && schemaVersion >= 1 &&
        schemaVersion <= kSchemaVersion) {
        return schemaVersion;
    }
    if (allowNewFile && applicationId == 0 && schemaVersion == 0) {
        Statement tables(database,
            "SELECT COUNT(*) FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%'");
        if (tables.next() && tables.columnInt64(0) == 0) {
            return 0;
        }
    }
    if (applicationId != kApplicationId) {
        throw std::runtime_error("File is not a supported VGEO model.");
    }
    throw std::runtime_error("Unsupported VGEO schema version.");
}

void createSchema(Database& database) {
    database.execute(R"(
        CREATE TABLE IF NOT EXISTS model (
            id INTEGER PRIMARY KEY CHECK (id = 1),
            name TEXT NOT NULL
        );
        CREATE TABLE IF NOT EXISTS model_properties (
            key TEXT PRIMARY KEY NOT NULL,
            value_type INTEGER NOT NULL,
            text_value TEXT,
            integer_value INTEGER,
            real_value REAL,
            CHECK (
                (value_type = 0 AND text_value IS NULL AND integer_value IS NOT NULL AND
                    integer_value IN (0, 1) AND real_value IS NULL) OR
                (value_type = 1 AND text_value IS NULL AND integer_value IS NOT NULL AND real_value IS NULL) OR
                (value_type = 2 AND text_value IS NULL AND integer_value IS NULL AND real_value IS NOT NULL) OR
                (value_type = 3 AND text_value IS NOT NULL AND integer_value IS NULL AND real_value IS NULL)
            )
        );
        CREATE TABLE IF NOT EXISTS meshes (
            id INTEGER PRIMARY KEY,
            name TEXT NOT NULL
        );
        CREATE TABLE IF NOT EXISTS mesh_properties (
            mesh_id INTEGER NOT NULL,
            key TEXT NOT NULL,
            value_type INTEGER NOT NULL,
            text_value TEXT,
            integer_value INTEGER,
            real_value REAL,
            PRIMARY KEY (mesh_id, key),
            FOREIGN KEY (mesh_id) REFERENCES meshes(id) ON DELETE CASCADE,
            CHECK (
                (value_type = 0 AND text_value IS NULL AND integer_value IS NOT NULL AND
                    integer_value IN (0, 1) AND real_value IS NULL) OR
                (value_type = 1 AND text_value IS NULL AND integer_value IS NOT NULL AND real_value IS NULL) OR
                (value_type = 2 AND text_value IS NULL AND integer_value IS NULL AND real_value IS NOT NULL) OR
                (value_type = 3 AND text_value IS NOT NULL AND integer_value IS NULL AND real_value IS NULL)
            )
        );
        CREATE TABLE IF NOT EXISTS vertices (
            mesh_id INTEGER NOT NULL,
            vertex_id INTEGER NOT NULL,
            x REAL NOT NULL,
            y REAL NOT NULL,
            z REAL NOT NULL,
            PRIMARY KEY (mesh_id, vertex_id),
            FOREIGN KEY (mesh_id) REFERENCES meshes(id) ON DELETE CASCADE
        );
        CREATE TABLE IF NOT EXISTS point_data_arrays (
            mesh_id INTEGER NOT NULL,
            array_id INTEGER NOT NULL,
            name TEXT NOT NULL,
            component_count INTEGER NOT NULL CHECK (component_count > 0),
            value_type INTEGER NOT NULL CHECK (value_type IN (0, 1)),
            array_kind INTEGER NOT NULL CHECK (array_kind BETWEEN 0 AND 7),
            data_blob BLOB NOT NULL,
            PRIMARY KEY (mesh_id, array_id),
            UNIQUE (mesh_id, name),
            FOREIGN KEY (mesh_id) REFERENCES meshes(id) ON DELETE CASCADE
        );
        CREATE TABLE IF NOT EXISTS cells (
            mesh_id INTEGER NOT NULL,
            cell_id INTEGER NOT NULL,
            cell_type INTEGER NOT NULL CHECK (cell_type BETWEEN 1 AND 6),
            connectivity BLOB NOT NULL,
            PRIMARY KEY (mesh_id, cell_id),
            FOREIGN KEY (mesh_id) REFERENCES meshes(id) ON DELETE CASCADE
        );
        CREATE TABLE IF NOT EXISTS regions (
            mesh_id INTEGER NOT NULL,
            region_id INTEGER NOT NULL,
            name TEXT NOT NULL,
            PRIMARY KEY (mesh_id, region_id),
            FOREIGN KEY (mesh_id) REFERENCES meshes(id) ON DELETE CASCADE
        );
        CREATE TABLE IF NOT EXISTS region_properties (
            mesh_id INTEGER NOT NULL,
            region_id INTEGER NOT NULL,
            key TEXT NOT NULL,
            value_type INTEGER NOT NULL,
            text_value TEXT,
            integer_value INTEGER,
            real_value REAL,
            PRIMARY KEY (mesh_id, region_id, key),
            FOREIGN KEY (mesh_id, region_id) REFERENCES regions(mesh_id, region_id) ON DELETE CASCADE,
            CHECK (
                (value_type = 0 AND text_value IS NULL AND integer_value IS NOT NULL AND
                    integer_value IN (0, 1) AND real_value IS NULL) OR
                (value_type = 1 AND text_value IS NULL AND integer_value IS NOT NULL AND real_value IS NULL) OR
                (value_type = 2 AND text_value IS NULL AND integer_value IS NULL AND real_value IS NOT NULL) OR
                (value_type = 3 AND text_value IS NOT NULL AND integer_value IS NULL AND real_value IS NULL)
            )
        );
        CREATE TABLE IF NOT EXISTS region_cells (
            mesh_id INTEGER NOT NULL,
            region_id INTEGER NOT NULL,
            cell_id INTEGER NOT NULL,
            PRIMARY KEY (mesh_id, region_id, cell_id),
            FOREIGN KEY (mesh_id, region_id) REFERENCES regions(mesh_id, region_id) ON DELETE CASCADE,
            FOREIGN KEY (mesh_id, cell_id) REFERENCES cells(mesh_id, cell_id) ON DELETE CASCADE
        );
    )");
}

void bindIndex(Statement& statement, int parameter, std::size_t index) {
    if (index > static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max())) {
        throw std::runtime_error("Model index exceeds SQLite's integer range.");
    }
    statement.bindInt64(parameter, static_cast<std::int64_t>(index));
}

}

void validateModel(const GeologicalModel& model) {
    if (model.name.empty() || model.name.find('\0') != std::string::npos) {
        throw std::invalid_argument("A geological model must have a valid name.");
    }
    if (model.meshes.empty()) {
        throw std::invalid_argument("A geological model must contain at least one mesh.");
    }
    validateProperties(model.properties, "Model");

    std::set<std::string> meshNames;
    for (const Mesh& mesh : model.meshes) {
        if (mesh.name.empty() || mesh.name.find('\0') != std::string::npos) {
            throw std::invalid_argument("Every mesh must have a valid name.");
        }
        if (!meshNames.insert(mesh.name).second) {
            throw std::invalid_argument("Mesh names must be unique within a model.");
        }
        if (mesh.vertices.empty() || mesh.cells.empty()) {
            throw std::invalid_argument("Every mesh must contain vertices and cells.");
        }
        validateProperties(mesh.properties, "Mesh");

        for (const Vertex& vertex : mesh.vertices) {
            if (!std::isfinite(vertex.x) || !std::isfinite(vertex.y) || !std::isfinite(vertex.z)) {
                throw std::invalid_argument("Mesh coordinates must be finite.");
            }
        }
        std::set<std::string> pointDataNames;
        for (const PointDataArray& array : mesh.pointDataArrays) {
            if (array.name.empty() || array.name.find('\0') != std::string::npos ||
                !pointDataNames.insert(array.name).second) {
                throw std::invalid_argument("Point data arrays must have unique, valid names.");
            }
            if (array.componentCount == 0 ||
                array.componentCount > std::numeric_limits<std::size_t>::max() / mesh.vertices.size() ||
                array.values.size() != array.componentCount * mesh.vertices.size()) {
                throw std::invalid_argument("Point data array values do not match the mesh vertices.");
            }
            if (static_cast<std::uint8_t>(array.kind) >
                static_cast<std::uint8_t>(PointDataKind::GlobalIds)) {
                throw std::invalid_argument("Point data array has an unsupported kind.");
            }
            const bool integerValues = std::holds_alternative<std::int64_t>(array.values.front());
            for (const PointDataValue& value : array.values) {
                if (std::holds_alternative<std::int64_t>(value) != integerValues) {
                    throw std::invalid_argument("Point data arrays cannot mix integer and real values.");
                }
                if (const auto* number = std::get_if<double>(&value)) {
                    if (!std::isfinite(*number)) {
                        throw std::invalid_argument("Point data arrays cannot contain non-finite values.");
                    }
                }
            }
        }
        for (const Cell& cell : mesh.cells) {
            const int arity = cellArity(cell.type);
            if (arity == 0 || cell.vertexIndices.size() != static_cast<std::size_t>(arity)) {
                throw std::invalid_argument("Cell connectivity does not match its cell type.");
            }
            std::set<std::uint64_t> uniqueVertices;
            for (const std::uint64_t index : cell.vertexIndices) {
                if (index >= mesh.vertices.size()) {
                    throw std::invalid_argument("Cell references a vertex outside its mesh.");
                }
                if (!uniqueVertices.insert(index).second) {
                    throw std::invalid_argument("A cell cannot reference the same vertex more than once.");
                }
            }
        }

        std::set<std::string> regionNames;
        for (const Region& region : mesh.regions) {
            if (region.name.empty() || region.name.find('\0') != std::string::npos) {
                throw std::invalid_argument("Every region must have a valid name.");
            }
            if (!regionNames.insert(region.name).second) {
                throw std::invalid_argument("Region names must be unique within a mesh.");
            }
            validateProperties(region.properties, "Region");
            std::set<std::uint64_t> uniqueCells;
            for (const std::uint64_t index : region.cellIndices) {
                if (index >= mesh.cells.size()) {
                    throw std::invalid_argument("Region references a cell outside its mesh.");
                }
                if (!uniqueCells.insert(index).second) {
                    throw std::invalid_argument("A region cannot contain the same cell more than once.");
                }
            }
        }
    }
}

void ModelFile::save(const std::filesystem::path& path, const GeologicalModel& model) {
    if (path.empty()) {
        throw std::invalid_argument("A VGEO file path is required.");
    }
    validateModel(model);
    Database database(path, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE);
    database.execute("PRAGMA foreign_keys = ON");
    verifyFile(database, true);

    Transaction transaction(database);
    createSchema(database);
    database.execute("PRAGMA application_id = 0x5647454F");
    database.execute("PRAGMA user_version = 2");
    database.execute("DELETE FROM meshes");
    database.execute("DELETE FROM model_properties");
    database.execute("DELETE FROM model");

    {
        Statement statement(database, "INSERT INTO model (id, name) VALUES (1, ?)");
        statement.bindText(1, model.name);
        statement.execute();
    }
    insertProperties(database, model.properties,
        "INSERT INTO model_properties (key, value_type, text_value, integer_value, real_value) "
        "VALUES (?, ?, ?, ?, ?)", -1);

    for (std::size_t meshIndex = 0; meshIndex < model.meshes.size(); ++meshIndex) {
        const Mesh& mesh = model.meshes[meshIndex];
        const std::int64_t meshId = sqlInteger(meshIndex);
        {
            Statement statement(database, "INSERT INTO meshes (id, name) VALUES (?, ?)");
            statement.bindInt64(1, meshId);
            statement.bindText(2, mesh.name);
            statement.execute();
        }
        insertProperties(database, mesh.properties,
            "INSERT INTO mesh_properties "
            "(mesh_id, key, value_type, text_value, integer_value, real_value) "
            "VALUES (?, ?, ?, ?, ?, ?)", meshId);

        Statement vertexStatement(database,
            "INSERT INTO vertices (mesh_id, vertex_id, x, y, z) VALUES (?, ?, ?, ?, ?)");
        for (std::size_t vertexIndex = 0; vertexIndex < mesh.vertices.size(); ++vertexIndex) {
            const Vertex& vertex = mesh.vertices[vertexIndex];
            vertexStatement.bindInt64(1, meshId);
            bindIndex(vertexStatement, 2, vertexIndex);
            vertexStatement.bindDouble(3, vertex.x);
            vertexStatement.bindDouble(4, vertex.y);
            vertexStatement.bindDouble(5, vertex.z);
            vertexStatement.execute();
        }

        Statement pointDataStatement(database,
            "INSERT INTO point_data_arrays "
            "(mesh_id, array_id, name, component_count, value_type, array_kind, data_blob) "
            "VALUES (?, ?, ?, ?, ?, ?, ?)");
        for (std::size_t arrayIndex = 0; arrayIndex < mesh.pointDataArrays.size(); ++arrayIndex) {
            const PointDataArray& array = mesh.pointDataArrays[arrayIndex];
            pointDataStatement.bindInt64(1, meshId);
            bindIndex(pointDataStatement, 2, arrayIndex);
            pointDataStatement.bindText(3, array.name);
            bindIndex(pointDataStatement, 4, array.componentCount);
            pointDataStatement.bindInt(
                5,
                std::holds_alternative<std::int64_t>(array.values.front()) ? 0 : 1
            );
            pointDataStatement.bindInt(6, static_cast<int>(array.kind));
            pointDataStatement.bindBlob(7, encodePointDataValues(array));
            pointDataStatement.execute();
        }

        Statement cellStatement(database,
            "INSERT INTO cells (mesh_id, cell_id, cell_type, connectivity) VALUES (?, ?, ?, ?)");
        for (std::size_t cellIndex = 0; cellIndex < mesh.cells.size(); ++cellIndex) {
            const Cell& cell = mesh.cells[cellIndex];
            cellStatement.bindInt64(1, meshId);
            bindIndex(cellStatement, 2, cellIndex);
            cellStatement.bindInt(3, static_cast<int>(cell.type));
            cellStatement.bindBlob(4, encodeConnectivity(cell.vertexIndices));
            cellStatement.execute();
        }

        for (std::size_t regionIndex = 0; regionIndex < mesh.regions.size(); ++regionIndex) {
            const Region& region = mesh.regions[regionIndex];
            const std::int64_t regionId = sqlInteger(regionIndex);
            {
                Statement statement(database,
                    "INSERT INTO regions (mesh_id, region_id, name) VALUES (?, ?, ?)");
                statement.bindInt64(1, meshId);
                statement.bindInt64(2, regionId);
                statement.bindText(3, region.name);
                statement.execute();
            }
            insertProperties(database, region.properties,
                "INSERT INTO region_properties "
                "(mesh_id, region_id, key, value_type, text_value, integer_value, real_value) "
                "VALUES (?, ?, ?, ?, ?, ?, ?)", meshId, regionId);

            Statement membershipStatement(database,
                "INSERT INTO region_cells (mesh_id, region_id, cell_id) VALUES (?, ?, ?)");
            for (const std::uint64_t cellIndex : region.cellIndices) {
                membershipStatement.bindInt64(1, meshId);
                membershipStatement.bindInt64(2, regionId);
                membershipStatement.bindInt64(3, sqlInteger(cellIndex));
                membershipStatement.execute();
            }
        }
    }

    transaction.commit();
}

GeologicalModel ModelFile::load(const std::filesystem::path& path) {
    if (path.empty()) {
        throw std::invalid_argument("A VGEO file path is required.");
    }
    Database database(path, SQLITE_OPEN_READONLY);
    database.execute("PRAGMA foreign_keys = ON");
    database.execute("PRAGMA query_only = ON");
    const int schemaVersion = verifyFile(database, false);

    GeologicalModel model;
    {
        Statement statement(database, "SELECT name FROM model WHERE id = 1");
        if (!statement.next()) {
            throw std::runtime_error("VGEO file does not contain a model record.");
        }
        model.name = statement.columnText(0);
        if (statement.next()) {
            throw std::runtime_error("VGEO file contains multiple model records.");
        }
    }
    model.properties = readProperties(database,
        "SELECT key, value_type, text_value, integer_value, real_value "
        "FROM model_properties ORDER BY key");

    Statement meshStatement(database, "SELECT id, name FROM meshes ORDER BY id");
    while (meshStatement.next()) {
        const std::int64_t meshId = meshStatement.columnInt64(0);
        if (meshId < 0 || static_cast<std::uint64_t>(meshId) != model.meshes.size()) {
            throw std::runtime_error("VGEO file contains invalid mesh ordering.");
        }

        Mesh mesh;
        mesh.name = meshStatement.columnText(1);
        mesh.properties = readProperties(database,
            "SELECT key, value_type, text_value, integer_value, real_value "
            "FROM mesh_properties WHERE mesh_id = ? ORDER BY key", meshId);

        {
            Statement vertices(database,
                "SELECT vertex_id, x, y, z FROM vertices WHERE mesh_id = ? ORDER BY vertex_id");
            vertices.bindInt64(1, meshId);
            while (vertices.next()) {
                const std::int64_t vertexId = vertices.columnInt64(0);
                if (vertexId < 0 || static_cast<std::uint64_t>(vertexId) != mesh.vertices.size()) {
                    throw std::runtime_error("VGEO file contains invalid vertex ordering.");
                }
                mesh.vertices.push_back({vertices.columnDouble(1), vertices.columnDouble(2),
                    vertices.columnDouble(3)});
            }
        }

        if (schemaVersion >= 2) {
            Statement arrays(database,
                "SELECT array_id, name, component_count, value_type, array_kind, data_blob "
                "FROM point_data_arrays WHERE mesh_id = ? ORDER BY array_id");
            arrays.bindInt64(1, meshId);
            while (arrays.next()) {
                const std::int64_t arrayId = arrays.columnInt64(0);
                if (arrayId < 0 ||
                    static_cast<std::uint64_t>(arrayId) != mesh.pointDataArrays.size()) {
                    throw std::runtime_error("VGEO file contains invalid point data array ordering.");
                }
                const std::int64_t componentCount = arrays.columnInt64(2);
                if (componentCount <= 0 ||
                    static_cast<std::uint64_t>(componentCount) >
                        std::numeric_limits<std::size_t>::max()) {
                    throw std::runtime_error("VGEO file contains an invalid point data component count.");
                }
                const int valueType = arrays.columnInt(3);
                if (valueType != 0 && valueType != 1) {
                    throw std::runtime_error("VGEO file contains an unsupported point data value type.");
                }
                const int arrayKind = arrays.columnInt(4);
                if (arrayKind < static_cast<int>(PointDataKind::Scalar) ||
                    arrayKind > static_cast<int>(PointDataKind::GlobalIds)) {
                    throw std::runtime_error("VGEO file contains an unsupported point data array kind.");
                }
                PointDataArray array;
                array.name = arrays.columnText(1);
                array.componentCount = static_cast<std::size_t>(componentCount);
                array.kind = static_cast<PointDataKind>(arrayKind);
                array.values = decodePointDataValues(
                    arrays.columnBlob(5),
                    valueType == 0,
                    mesh.vertices.size(),
                    array.componentCount
                );
                mesh.pointDataArrays.push_back(std::move(array));
            }
        }

        {
            Statement cells(database,
                "SELECT cell_id, cell_type, connectivity FROM cells "
                "WHERE mesh_id = ? ORDER BY cell_id");
            cells.bindInt64(1, meshId);
            while (cells.next()) {
                const std::int64_t cellId = cells.columnInt64(0);
                if (cellId < 0 || static_cast<std::uint64_t>(cellId) != mesh.cells.size()) {
                    throw std::runtime_error("VGEO file contains invalid cell ordering.");
                }
                const int type = cells.columnInt(1);
                if (!isValidCellType(type)) {
                    throw std::runtime_error("VGEO file contains an unsupported cell type.");
                }
                mesh.cells.push_back({
                    static_cast<CellType>(type),
                    decodeConnectivity(cells.columnBlob(2))
                });
            }
        }

        {
            Statement regions(database,
                "SELECT region_id, name FROM regions WHERE mesh_id = ? ORDER BY region_id");
            regions.bindInt64(1, meshId);
            while (regions.next()) {
                const std::int64_t regionId = regions.columnInt64(0);
                if (regionId < 0 || static_cast<std::uint64_t>(regionId) != mesh.regions.size()) {
                    throw std::runtime_error("VGEO file contains invalid region ordering.");
                }
                Region region;
                region.name = regions.columnText(1);
                region.properties = readProperties(database,
                    "SELECT key, value_type, text_value, integer_value, real_value "
                    "FROM region_properties WHERE mesh_id = ? AND region_id = ? ORDER BY key",
                    meshId, regionId);
                {
                    Statement memberships(database,
                        "SELECT cell_id FROM region_cells "
                        "WHERE mesh_id = ? AND region_id = ? ORDER BY cell_id");
                    memberships.bindInt64(1, meshId);
                    memberships.bindInt64(2, regionId);
                    while (memberships.next()) {
                        const std::int64_t cellId = memberships.columnInt64(0);
                        if (cellId < 0) {
                            throw std::runtime_error("VGEO file contains an invalid region cell index.");
                        }
                        region.cellIndices.push_back(static_cast<std::uint64_t>(cellId));
                    }
                }
                mesh.regions.push_back(std::move(region));
            }
        }

        model.meshes.push_back(std::move(mesh));
    }

    validateModel(model);
    return model;
}

}
