#pragma once

#include <filesystem>

namespace Ursa::Editor
{
int RunSceneAuthor(const std::filesystem::path& directory, const std::filesystem::path& manifestPath);
}
