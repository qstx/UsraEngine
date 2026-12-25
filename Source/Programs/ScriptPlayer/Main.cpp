#include <Vfs/LogSession.hpp>
#include <Core/Log.hpp>
#include <Core/Profiler.hpp>
#include <Core/StringInterop.hpp>
#include <Scripting/DotNet/ScriptPlayerRuntime.hpp>
#include <Vfs/AssetRoots.hpp>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <utility>

namespace
{
void Done(Ursa::Result<void> result)
{
	if (!result)
	{
		throw std::runtime_error(Ursa::ToStdString(result.error));
	}
}
} // namespace

int main(int argc, char** argv)
{
	using namespace Ursa;
	URSA_PROFILE_APP("UrsaScriptPlayer");
	LogSession logging;
	try
	{
		Scripting::ScriptPlayerLaunchOptions options;
		options.content = CurrentExecutablePath().parent_path() / "Content";
		for (int index = 1; index < argc; ++index)
		{
			const String argument = argv[index];
			if (argument == "--hidden")
			{
				options.visible = false;
			}
			else if (argument == "--replay" && index + 1 < argc)
			{
				options.replayPath = std::filesystem::u8path(argv[++index]);
			}
			else if (argument == "--frames" && index + 1 < argc)
			{
				options.frames = static_cast<UInt32>(std::stoul(argv[++index]));
			}
			else if (argument == "--pak" && index + 1 < argc)
			{
				options.package = std::filesystem::absolute(std::filesystem::u8path(argv[++index]));
			}
			else if (argument == "--capture" && index + 1 < argc)
			{
				options.captureOutput = std::filesystem::u8path(argv[++index]);
			}
			else if (argument == "--capture-frame" && index + 1 < argc)
			{
				const std::string text = argv[++index];
				std::size_t end = 0;
				const auto value = std::stoull(text, &end);
				if (!value || value > UINT32_MAX || end != text.size())
				{
					throw std::runtime_error("--capture-frame must be between 1 and 4294967295");
				}
				options.captureFrame = static_cast<UInt32>(value);
			}
			else if (argument == "--content" && index + 1 < argc)
			{
				options.content = std::filesystem::absolute(std::filesystem::u8path(argv[++index]));
			}
			else if (argument == "--project" && index + 1 < argc)
			{
				options.project = std::filesystem::absolute(std::filesystem::u8path(argv[++index]));
			}
			else if (argument == "--engine" && index + 1 < argc)
			{
				options.engineAssets = std::filesystem::absolute(std::filesystem::u8path(argv[++index]));
			}
			else if (argument == "--scene" && index + 1 < argc)
			{
				options.scenePath = ToUrsaString(std::filesystem::u8path(argv[++index]).generic_string());
			}
			else if (argument == "--stress-window")
			{
				options.stressWindow = true;
			}
			else
			{
				throw std::runtime_error(
				    "Usage: UrsaScriptPlayer [--project <directory> | --content <directory> | "
				    "--pak <Content.pak>] [--engine <Engine/Assets>] [--scene <asset path>] "
				    "[--hidden] [--frames N] [--replay <file>] [--capture <output.png>] [--capture-frame N]");
			}
		}
		Done(Scripting::RunScriptPlayer(std::move(options)));
		return 0;
	}
	catch (const std::exception& error)
	{
		URSA_LOG_ERROR("Player", ToUrsaString(error.what()));
		return 1;
	}
}
