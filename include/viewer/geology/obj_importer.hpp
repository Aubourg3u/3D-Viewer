#pragma once

#include "viewer/geology/model.hpp"

#include <filesystem>

namespace viewer::geology {

GeologicalModel importWavefrontObj(const std::filesystem::path& path);

}
