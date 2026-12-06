#pragma once

#include "viewer/geology/model.hpp"

#include <filesystem>

namespace viewer::geology {

GeologicalModel importLegacyVtkAscii(const std::filesystem::path& path);

}
