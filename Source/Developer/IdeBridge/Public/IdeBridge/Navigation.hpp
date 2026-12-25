#pragma once

#include <filesystem>

namespace Ursa::Developer
{
int OpenSource(const std::filesystem::path& ide, const std::filesystem::path& workspace,
               const std::filesystem::path& file, int line, int column);
}
