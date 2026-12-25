#pragma once

#include <Gui/GuiCanvas.hpp>
#include <Scripting/DotNet/DotNetHost.hpp>
#include <Scripting/DotNet/ManagedScriptRuntime.hpp>
#include <Scripting/ManagedSceneApi.hpp>
#include <Serialization/ResourceSession.hpp>
#include <Core/Log.hpp>

namespace Ursa::Editor
{
struct ManagedEditingSessionState
{
	std::unique_ptr<ResourceSession> resources;
	Scene assetScene;
	std::unique_ptr<Scripting::ManagedSceneApi> sceneApi;
};

struct ManagedPlaySessionState
{
	std::shared_ptr<Scripting::DotNetHost> host;
	std::shared_ptr<void> projectServices;
	std::unique_ptr<Scripting::ManagedSceneApi> sceneApi;
	std::unique_ptr<Scripting::ManagedScriptRuntime> scriptRuntime;
	UInt64 sessionId = 0;
	std::shared_ptr<Gui::Canvas> guiCanvas;
	UInt64 guiSequence = 0;
	std::unique_ptr<RuntimeSceneManager> sceneManager;
	bool sceneInitialized = false;

	~ManagedPlaySessionState()
	{
		if (sceneManager)
		{
			sceneManager->Close();
		}
		if (sceneApi)
		{
			sceneApi->SetSceneManager(nullptr);
		}
		sceneManager.reset();
		scriptRuntime.reset();
		if (host && sessionId)
		{
			auto closed = host->CloseScriptSession(sessionId);
			if (!closed)
			{
				URSA_LOG_ERROR("Script", closed.error);
			}
		}
		sceneApi.reset();
	}
};
} // namespace Ursa::Editor
