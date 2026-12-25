#include <Vfs/LogSession.hpp>
#include <Core/Types.hpp>
#include <Application/EditorLauncher.hpp>
#include <Core/Log.hpp>
#include <Core/Profiler.hpp>
#include <Core/StringInterop.hpp>
#include <cstdlib>
#include <filesystem>
#include <iostream>

int main(int argc, char** argv)
{
	URSA_PROFILE_APP("UrsaEditor");
	Ursa::LogSession logging;
	URSA_LOG_INFO("Editor", "Starting UrsaEditor");
	Ursa::Editor::EditorLaunchOptions options;
	for (int index = 1; index < argc; ++index)
	{
		const Ursa::String argument = argv[index];
		if (argument == "--hidden")
		{
			options.visible = false;
		}
		else if (argument == "--play")
		{
			options.startupPlay = true;
		}
		else if (argument == "--frames" && index + 1 < argc)
		{
			options.frames = static_cast<Ursa::UInt32>(std::strtoul(argv[++index], nullptr, 10));
		}
		else if (argument == "--pak" && index + 1 < argc)
		{
			options.package = std::filesystem::u8path(argv[++index]);
		}
		else if (argument == "--capture" && index + 1 < argc)
		{
			options.captureOutput = std::filesystem::u8path(argv[++index]);
		}
		else if (argument == "--capture-frame" && index + 1 < argc)
		{
			char* end = nullptr;
			const auto value = std::strtoull(argv[++index], &end, 10);
			if (!value || value > UINT32_MAX || !end || *end)
			{
				std::cerr << "--capture-frame must be between 1 and 4294967295\n";
				return 2;
			}
			options.captureFrame = static_cast<Ursa::UInt32>(value);
		}
		else if (argument == "--project" && index + 1 < argc)
		{
			options.projectRoot = std::filesystem::u8path(argv[++index]);
		}
		else if (argument == "--icon" && index + 1 < argc)
		{
			options.windowIcon = std::filesystem::u8path(argv[++index]);
		}
		else if ((argument == "--scene" || argument == "--asset") && index + 1 < argc)
		{
			options.initialScene = std::filesystem::u8path(argv[++index]);
		}
		else if (argument == "--view" && index + 1 < argc)
		{
			const Ursa::String view = argv[++index];
			if (view != "Scene" && view != "Game" && view != "Material Preview" && view != "Inspector")
			{
				std::cerr << "--view must be Scene, Game, Material Preview or Inspector\n";
				return 2;
			}
			options.startupWindow = view;
		}
		else
		{
			std::cerr << "Unknown editor option: " << argument.c_str() << '\n';
			return 2;
		}
	}

	if (options.projectRoot.empty())
	{
		std::cerr << "Usage: UrsaEditor --project <project-directory> [--scene <relative-scene-path>] "
		             "[--asset <asset path>] [--view <Scene|Game|Material Preview|Inspector>] [--hidden] [--frames N] "
		             "[--play] [--icon <image.png>] [--capture <output.png>] [--capture-frame N]\n";
		return 2;
	}
	if (options.initialScene.is_absolute())
	{
		std::cerr << "--scene/--asset must be relative to the project Assets folder\n";
		return 2;
	}
	return Ursa::Editor::RunEditor(std::move(options));
}
