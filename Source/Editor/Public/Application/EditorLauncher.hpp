#pragma once

#include <Core/Containers.hpp>
#include <Core/Types.hpp>
#include <filesystem>

namespace Ursa::Editor
{
struct EditorLaunchOptions
{
	bool visible = true;
	Ursa::UInt32 frames = 0;
	std::filesystem::path captureOutput;
	Ursa::UInt32 captureFrame = 1;
	std::filesystem::path projectRoot;
	std::filesystem::path package;
	std::filesystem::path initialScene;
	std::filesystem::path windowIcon;
	Ursa::String startupWindow;
	bool startupPlay = false;
};

int RunEditor(EditorLaunchOptions options);
} // namespace Ursa::Editor
