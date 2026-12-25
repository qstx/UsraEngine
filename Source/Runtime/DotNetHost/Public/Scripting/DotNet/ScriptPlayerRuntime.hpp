#pragma once

#include <Core/Containers.hpp>
#include <Core/Result.hpp>
#include <Core/Types.hpp>
#include <filesystem>

namespace Ursa::Scripting
{
struct ScriptPlayerLaunchOptions
{
	bool visible = true;
	UInt32 frames = 0;
	std::filesystem::path captureOutput;
	UInt32 captureFrame = 1;
	std::filesystem::path content;
	std::filesystem::path project;
	std::filesystem::path engineAssets;
	std::filesystem::path package;
	String scenePath;
	std::filesystem::path replayPath;
	bool stressWindow = false;
};

Result<void> RunScriptPlayer(ScriptPlayerLaunchOptions options);
} // namespace Ursa::Scripting
