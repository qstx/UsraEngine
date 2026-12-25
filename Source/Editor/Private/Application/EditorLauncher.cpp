#include <Application/EditorLauncher.hpp>
#include <Application/EditorApplication.hpp>
#include <Core/Log.hpp>
#include <Core/Profiler.hpp>
#include <Core/StringInterop.hpp>
#include <Vfs/VirtualPath.hpp>
#include <cstdlib>
#include <filesystem>
#include <iostream>

int Ursa::Editor::RunEditor(EditorLaunchOptions options)
{
	Ursa::Editor::EditorApplication editor;
	if (!options.windowIcon.empty())
	{
		auto configured = editor.SetWindowIcon(options.windowIcon);
		if (!configured)
		{
			URSA_LOG_CRITICAL("Editor", configured.error);
			return 2;
		}
	}
	if (options.startupPlay && options.initialScene.extension() != ".ursascene")
	{
		std::cerr << "--play requires a .ursascene startup asset\n";
		return 2;
	}
	editor.SetStartupWindow(std::move(options.startupWindow));
	editor.SetStartupPlay(options.startupPlay);
	if (!options.captureOutput.empty())
	{
		auto configured = editor.SetFrameCapture(options.captureOutput, options.captureFrame);
		if (!configured)
		{
			URSA_LOG_CRITICAL("Capture", configured.error);
			return 2;
		}
	}
	auto opened = editor.OpenProject(options.projectRoot, options.package);
	if (!opened)
	{
		URSA_LOG_CRITICAL("Editor", opened.error);
		return 1;
	}
	if (!options.initialScene.empty())
	{
		auto scenePath =
		    Ursa::VirtualPath::Parse(Ursa::String("prj:") + Ursa::ToUrsaString(options.initialScene.generic_string()));
		if (!scenePath)
		{
			URSA_LOG_CRITICAL("Editor", scenePath.error);
			return 1;
		}
		editor.SetStartupAsset(scenePath.value);
	}
	auto result = editor.Run(1280, 720, "Ursa Editor", options.visible, options.frames);
	if (!result)
	{
		URSA_LOG_CRITICAL("Editor", result.error);
		return 1;
	}
	URSA_LOG_INFO("Editor", "UrsaEditor stopped");
	return 0;
}
