#include <Scripting/DotNet/ScriptPlayerRuntime.hpp>

#include <Application/Application.hpp>
#include <Application/FrameReplay.hpp>
#include <Application/RuntimeSceneManager.hpp>
#include <Core/Log.hpp>
#include <Core/StringInterop.hpp>
#include <Gui/GuiCanvas.hpp>
#include <Gui/GuiInput.hpp>
#include <Rendering/Pipeline/GraphicsSettings.hpp>
#include <Scripting/DotNet/DotNetHost.hpp>
#include <Scripting/DotNet/ManagedScriptRuntime.hpp>
#include <Scripting/ManagedSceneApi.hpp>
#include <Serialization/JsonResource.hpp>
#include <Serialization/PrefabResource.hpp>
#include <Serialization/SceneResource.hpp>
#include <Vfs/AssetRoots.hpp>
#include <Vfs/DirectoryFileProvider.hpp>
#include <Vfs/PakArchive.hpp>
#include <Vfs/RuntimeContent.hpp>
#include <Vfs/RuntimeMountProfile.hpp>
#include <stdexcept>
#include <utility>

namespace Ursa::Scripting
{
namespace
{
template <class T> T Take(Result<T> result)
{
	if (!result)
	{
		throw std::runtime_error(ToStdString(result.error));
	}
	return std::move(result.value);
}

void Done(Result<void> result)
{
	if (!result)
	{
		throw std::runtime_error(ToStdString(result.error));
	}
}

VirtualPath Path(const char* value)
{
	return Take(VirtualPath::Parse(value));
}

class ScriptPlayer final : public Application
{
public:
	std::unique_ptr<FrameReplay> replay;

	Result<void> FinishReplay()
	{
		return replay ? replay->Finish() : Result<void>{};
	}

	~ScriptPlayer() override
	{
		if (scene)
		{
			scene->Clear();
		}
		OnStop();
	}

	explicit ScriptPlayer(std::shared_ptr<VirtualFileSystem> files, String scenePath, String manifestPath,
	                      bool stressWindow)
	    : files(std::move(files)), scenePath(std::move(scenePath)), manifestPath(std::move(manifestPath)),
	      stressWindow(stressWindow)
	{
	}

private:
	Result<void> OnStart() override
	{
		URSA_LOG_INFO("RHI", "Vulkan adapter: " + device->AdapterInfo().name);
		auto builds = Take(ReadSceneBuildSettings(*files, {}, true));
		if (scenePath.empty())
		{
			if (!builds.configured || builds.scenes.empty())
			{
				return Result<void>::Failure(
				    "Player has no startup Scene. Configure enabled scenes in ProjectSettings/BuildSettings.json and "
				    "reimport, or pass --scene <asset path>.");
			}
			scenePath = builds.scenes.front().path.relative;
		}
		if (scenePath.rfind("prj:", 0) == 0)
		{
			scenePath.erase(0, 4);
		}
		if (scenePath.rfind("Assets/", 0) == 0)
		{
			scenePath.erase(0, 7);
		}
		if (const auto configured = builds.Resolve(scenePath); configured)
		{
			scenePath = configured.value.path.relative;
		}
		resources = Take(ResourceSession::Open(*files));
		ComponentRegistry registry;
		Done(RegisterBuiltinComponents(registry));
		ComponentLoadContext context(*resources);
		auto sceneVirtualPath = Take(VirtualPath::Parse(String("prj:") + scenePath));
		auto document = Take(ReadJsonResource(*files, sceneVirtualPath, ResourceKind::Scene));
		if (document.contains("instances"))
		{
			auto loaded = Take(LoadLinkedSceneResource(*files, sceneVirtualPath, registry, context));
			linkedScene = std::make_unique<LinkedSceneResource>(std::move(loaded));
			scene = std::shared_ptr<Scene>(linkedScene->scene.get(), [](Scene*) {});
		}
		else
		{
			auto loaded = Take(DecodeSceneDocument(sceneVirtualPath.ToString(), document, registry, context));
			scene = std::shared_ptr<Scene>(std::move(loaded.scene));
		}
		sceneApi = std::make_unique<ManagedSceneApi>(*scene, resources.get(),
		                                             [this](const String& title)
		                                             {
			                                             if (window)
			                                             {
				                                             window->SetTitle(title);
			                                             }
		                                             });
		sceneApi->SetRenderDevice(device);
		sceneApi->SetRenderWindow(swapchain);
		host = Take(DotNetHost::Create());
		ManagedHostFiles bootstrap;
		bootstrap.runtimeConfig = Path("ursa:Managed/Ursa.ManagedHost.runtimeconfig.json");
		bootstrap.entryAssembly = Path("ursa:Managed/Ursa.ManagedHost.dll");
		bootstrap.dependencies = {Path("ursa:Managed/Ursa.ManagedHost.deps.json"),
		                          Path("ursa:Managed/Ursa.Runtime.dll"), Path("ursa:Managed/Ursa.Rendering.dll"),
		                          Path("ursa:Managed/Ursa.Bindings.dll")};
		Done(host->Start(*files, bootstrap,
		                 [](UInt32 level, const String& message)
		                 {
			                 if (level >= 4)
			                 {
				                 URSA_LOG_ERROR("Script", message);
			                 }
			                 else
			                 {
				                 URSA_LOG_INFO("Script", message);
			                 }
		                 }));
		domain = Take(host->CreateScriptSession(false, sceneApi.get()));
		Done(host->LoadScriptContent(domain, Take(VirtualPath::Parse(manifestPath))));
		const auto graphics = Take(Rendering::ReadGraphicsSettings(*files, true));
		Done(host->ConfigureRenderPipeline(domain, graphics.renderPipeline));
		runtime = std::make_unique<ManagedScriptRuntime>(*scene, *host, *sceneApi, domain);
		Done(runtime->AttachSerializedComponents());
		auto configuredScene = builds.Resolve(scenePath);
		BuildScene initial;
		if (configuredScene)
		{
			initial = std::move(configuredScene.value);
		}
		else
		{
			const auto path = Take(VirtualPath::Parse("prj:" + scenePath));
			const auto header = Take(ReadResourceHeader(*files, path));
			String name = path.FileName();
			if (name.size() > 10)
			{
				name.resize(name.size() - 10);
			}
			initial = {{header.id, 0}, name, path, -1};
		}
		sceneManager = std::make_unique<RuntimeSceneManager>(*scene, *resources, std::move(builds), std::move(initial));
		sceneApi->SetSceneManager(sceneManager.get());
		sceneManager->validateCandidate = [this](Scene& candidate) { return runtime->ValidateCandidate(candidate); };
		sceneManager->invalidateOldObjects = [this]() { return sceneApi->InvalidateSceneObjects(); };
		sceneManager->notify = [this](const RuntimeScene& info, bool loaded)
		{ return host->NotifySceneChange(domain, info, sceneApi->SessionIdentity(), loaded); };
		sceneManager->cancelInput = [this]()
		{
			gui.Reset();
			guiInput.Cancel();
			if (guiCanvas)
			{
				guiCanvas->Discard();
			}
			FrameRunner().ResetAccumulator();
			FrameRunner().SynchronizeInput(SampleInput());
		};
		guiCanvas = Take(Gui::Canvas::Create(device, *files));
		gui.measureText = [canvas = std::weak_ptr(guiCanvas)](const String& text)
		{
			auto owner = canvas.lock();
			if (!owner)
			{
				throw std::logic_error("Runtime GUI font session is closed");
			}
			return owner->MeasureText(text);
		};
		if (replay)
		{
			guiInput.SetReplayOnly();
		}
		Done(guiInput.Attach(window));
		gui.readClipboard = [this]() { return window->ClipboardText(); };
		gui.writeClipboard = [this](const String& value) { window->SetClipboardText(value); };
		return {};
	}

	FrameInput SampleInput() const
	{
		return replay ? replay->Input() : FrameInput::Capture(*window);
	}

	Result<void> OnSceneFrame(Float32 elapsed) override
	{
		auto result = RunSceneFrame(replay ? replay->FrameDelta() : elapsed);
		if (!result || !replay || !replay->NeedsState(frame))
		{
			return result;
		}
		ComponentRegistry registry;
		Done(RegisterBuiltinComponents(registry));
		auto graph = Take(EncodeSceneDocument(sceneManager->ActiveScene().asset.path.ToString(),
		                                      sceneManager->ActiveScene().asset.reference.guid, *scene, registry));
		nlohmann::json state = {{"scene", ToStdString(sceneManager->ActiveScene().asset.name)},
		                        {"buildIndex", sceneManager->ActiveScene().asset.buildIndex},
		                        {"objects", graph["gameObjects"].size()},
		                        {"hasLoadError", !sceneManager->LastLoadError().empty()},
		                        {"hasTextFocus", gui.HasTextFocus()},
		                        {"hasPointerCapture", gui.HasPointerCapture()},
		                        {"token", sceneManager->ActiveScene().token},
		                        {"behaviours", nlohmann::json::object()}};
		for (const auto& object : graph["gameObjects"])
		{
			for (const auto& component : object["components"])
			{
				if (component["type"] == "ursa.ScriptBehaviour")
				{
					state["behaviours"][component["data"]["typeName"].get<std::string>()] =
					    component["data"]["scriptPayload"]["Fields"];
				}
			}
		}
		return replay->Verify(frame, state);
	}

	Result<void> RunSceneFrame(Float32 elapsed)
	{
		const auto beforeLoad = FrameRunner().CurrentContext(window.get(), SampleInput());
		if (!sceneInitialized)
		{
			Done(sceneManager->Initialize(beforeLoad));
			sceneInitialized = true;
		}
		else if (sceneManager->IsLoading())
		{
			auto activated = sceneManager->ActivatePending(beforeLoad);
			RestartFrameClock();
			if (!activated)
			{
				return Result<void>::Failure(activated.error);
			}
			if (activated.value)
			{
				elapsed = 0;
			}
		}
		auto events = guiInput.Drain();
		if (guiInput.TakeFocusLost())
		{
			gui.CancelInput();
			FrameRunner().SynchronizeInput(SampleInput());
		}
		auto input = SampleInput();
		const Gui::Point viewport{Float32(window->FramebufferWidth()), Float32(window->FramebufferHeight())};
		if (viewport.x <= 0 || viewport.y <= 0 || !scene->CollectRenderData(viewport.x / viewport.y))
		{
			gui.CancelInput();
			guiCanvas->Discard();
			return FrameRunner().Tick(*scene, elapsed, window.get(), input);
		}
		const Float32 scaleX = viewport.x / Float32(std::max<UInt32>(1, window->Width()));
		const Float32 scaleY = viewport.y / Float32(std::max<UInt32>(1, window->Height()));
		for (auto& event : events)
		{
			event.mousePosition.x *= scaleX;
			event.mousePosition.y *= scaleY;
			if (event.type != Gui::EventType::ScrollWheel)
			{
				event.delta.x *= scaleX;
				event.delta.y *= scaleY;
			}
		}
		input.mouseX *= scaleX;
		input.mouseY *= scaleY;
		Done(FrameRunner().TickGui(*scene, elapsed, window.get(), input, gui, events, viewport));
		return guiCanvas->Build(gui, viewport);
	}

	Result<void> OnRender(Rendering::FrameCapture* capture) override
	{
		const bool checkpoint = replay && !replay->CapturePath().empty();
		if (checkpoint)
		{
			Done(capture->Configure(replay->CapturePath()));
		}
		const auto width = window->FramebufferWidth();
		const auto height = window->FramebufferHeight();
		if (!width || !height)
		{
			return checkpoint ? capture->Finish() : Result<void>{};
		}
		sceneApi->SetFrameCapture(capture);
		sceneApi->SetGameGuiOutput(++guiSequence, guiCanvas);
		auto result = host->RenderScene(domain, Float32(width) / Float32(height));
		// The surface can become suspended after the size sample but before image acquisition.
		if (!checkpoint && !result &&
		    result.error.find("Window render target is suspended while its framebuffer is zero sized") != String::npos)
		{
			return {};
		}
		// Do not let a suspended/missed render shift a checkpoint to a later frame.
		return result && checkpoint ? capture->Finish() : result;
	}

	Result<void> InitializeRenderPipeline() override
	{
		return {};
	}

	void OnSuspended() override
	{
		guiInput.Cancel();
		gui.CancelInput();
		if (guiCanvas)
		{
			guiCanvas->Discard();
		}
		FrameRunner().SynchronizeInput(SampleInput());
	}

	void OnStop() override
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
		sceneInitialized = false;
		guiInput.Detach();
		gui.Reset();
		guiCanvas.reset();
		runtime.reset();
		if (host && domain)
		{
			auto closed = host->CloseScriptSession(domain);
			if (!closed)
			{
				URSA_LOG_ERROR("Script", closed.error);
			}
			domain = 0;
		}
		sceneApi.reset();
		resources.reset();
	}

	Result<void> OnFrame(Float32) override
	{
		++frame;
		if (replay)
		{
			Done(replay->Feed(frame, *window));
		}
		if (stressWindow && frame == 5)
		{
			window->Resize(800, 600);
		}
		if (stressWindow && frame == 20)
		{
			window->Resize(960, 720);
		}
		if (stressWindow && frame == 35)
		{
			window->Resize(1280, 720);
		}
		if (stressWindow && frame == 50)
		{
			window->Resize(1024, 768);
		}
		if (stressWindow && frame == 10)
		{
			window->Minimize();
			window->Restore();
		}
		return {};
	}

	std::shared_ptr<VirtualFileSystem> files;
	Gui::Session gui;
	Gui::InputQueue guiInput;
	std::shared_ptr<Gui::Canvas> guiCanvas;
	UInt64 guiSequence = 0;
	String scenePath;
	String manifestPath;
	bool stressWindow = false;
	UInt32 frame = 0;
	std::unique_ptr<LinkedSceneResource> linkedScene;
	std::unique_ptr<ResourceSession> resources;
	std::unique_ptr<DotNetHost> host;
	std::unique_ptr<ManagedSceneApi> sceneApi;
	std::unique_ptr<ManagedScriptRuntime> runtime;
	std::unique_ptr<RuntimeSceneManager> sceneManager;
	bool sceneInitialized = false;
	UInt64 domain = 0;
};
} // namespace

Result<void> RunScriptPlayer(ScriptPlayerLaunchOptions options)
{
	try
	{
		if (!options.visible && !options.replayPath.empty())
		{
			FrameReplay::UseNonInteractiveDiagnostics();
		}
		if (!options.package.empty() && !options.project.empty())
		{
			throw std::runtime_error("Choose either --project or --pak");
		}
		RuntimeMountProfileConfig profile;
		profile.applicationId = "UrsaScriptPlayer";
		profile.mode = options.package.empty() ? RuntimeMountMode::LooseRuntime : RuntimeMountMode::PackagedRuntime;
		String manifestPath = "prj:__UrsaManaged/Game.json";
		if (options.package.empty())
		{
			if (options.project.empty())
			{
				profile.engineDirectories = {options.content / "Engine"};
				profile.projectAssetsDirectory = options.content / "Project";
			}
			else
			{
				if (options.engineAssets.empty())
				{
					const auto adjacentEngine = options.project.parent_path() / "Engine" / "Assets";
					options.engineAssets = std::filesystem::is_directory(adjacentEngine)
					                           ? adjacentEngine
					                           : std::filesystem::path(URSA_SCRIPT_PLAYER_ENGINE_ASSETS);
				}
				VirtualFileSystem sources;
				Done(sources.Mount(engineScheme, Take(ResolveEngineSourceRoot(options.engineAssets)),
				                   MountAccess::ReadOnly));
				Done(sources.Mount(projectScheme, options.project / "Assets", MountAccess::ReadOnly));
				if (std::filesystem::is_directory(options.project / "ProjectSettings"))
				{
					Done(sources.Mount(projectSettingsScheme, options.project / "ProjectSettings",
					                   MountAccess::ReadOnly));
				}
				auto libraryMount =
				    sources.Mount(editorLibraryScheme, options.project / "Library", MountAccess::ReadOnly);
				if (!libraryMount)
				{
					throw std::runtime_error(
					    "Project Library is missing; run UrsaAssetImport --project <project> before launching Player");
				}
				Done(sources.Mount(EngineFrameworkScheme(EngineBuildConfiguration()), EngineFrameworkDirectory(),
				                   MountAccess::ReadOnly));
				const auto ready =
				    Take(ReadRuntimeContent(sources, EngineBuildConfiguration(), "Player", "WindowsVulkan", &sources));
				const auto runtimeView =
				    Take(OpenRuntimeContentView(std::make_shared<VirtualFileSystem>(sources), ready));
				profile.mode = RuntimeMountMode::PackagedRuntime;
				for (const auto& provider : runtimeView.Providers())
				{
					profile.packagedProviders.push_back({provider.scheme, provider.provider});
				}
			}
		}
		else
		{
			auto archive = Take(PakArchive::Open(options.package));
			profile.packagedProviders = {{engineScheme, Take(archive->View(engineScheme))},
			                             {projectScheme, Take(archive->View(projectScheme))}};
		}
		auto files = std::make_shared<VirtualFileSystem>(Take(OpenRuntimeFileSystem(profile)));
		ConfigureEngineFileSystem(files);
		ScriptPlayer player(files, options.scenePath, manifestPath, options.stressWindow);
		if (!options.replayPath.empty())
		{
			player.replay = Take(FrameReplay::Open(options.replayPath));
			if (!options.captureOutput.empty() && player.replay->HasCaptures())
			{
				throw std::runtime_error("Choose replay checkpoints or --capture");
			}
			if (!options.frames)
			{
				options.frames = player.replay->EndFrame();
			}
		}
		if (!options.captureOutput.empty())
		{
			Done(player.SetFrameCapture(options.captureOutput, options.captureFrame));
		}
		Done(player.Run(1024, 720, "Ursa Script Player", options.visible, options.frames));
		Done(player.FinishReplay());
		return {};
	}
	catch (const std::exception& error)
	{
		return Result<void>::Failure(ToUrsaString(error.what()));
	}
}
} // namespace Ursa::Scripting
