#include <Application/EditorApplication.hpp>
#include <Core/StringInterop.hpp>
#include <Core/Log.hpp>
#include <Ui/EditorIcons.hpp>
#include <Assets/SceneDraft.hpp>
#include <Application/EditorManagedSessions.hpp>
#include <EditorIcon.hpp>
#include <stb_image.h>
#include <Inspector/ReferencePicker.hpp>
#include <Vfs/AssetRoots.hpp>
#include <Vfs/RuntimeMountProfile.hpp>
#include <Core/Profiler.hpp>
#include <Core/Memory/LinearAllocator.hpp>
#include <imgui_internal.h>
#include <fstream>
#include <limits>

namespace Ursa::Editor
{
EditorApplication::~EditorApplication()
{
	Icons::SetPanelResetAction({});
	if (assetImportJob.valid())
	{
		assetImportJob.wait();
	}
	if (assetScanJob.valid())
	{
		assetScanJob.wait();
	}
	FinishScriptJobs();
	play.Stop();
	assetPreview.reset();
	if (managedHost && editingScriptSession)
	{
		auto closed = managedHost->CloseScriptSession(editingScriptSession);
		if (!closed)
		{
			URSA_LOG_ERROR("Script", closed.error);
		}
	}
	editingScriptServices.reset();
}

Result<void> EditorApplication::OnStart()
{
	if (!startupAsset.scheme.empty())
	{
		return OpenEditorAsset(startupAsset);
	}
	if (documents && documents->Current())
	{
		return {};
	}
	if (workspace)
	{
		auto builds = ReadSceneBuildSettings(workspace->Index().Filesystem(), workspace->SourceAssetResolver());
		if (!builds)
		{
			return Result<void>::Failure(builds.error);
		}
		if (!builds.value.scenes.empty())
		{
			return OpenEditorAsset(builds.value.scenes.front().path);
		}
	}
	return {};
}

Result<void> EditorApplication::OpenProject(const std::filesystem::path& root, const std::filesystem::path& package)
{
	if (assetInspectorPanel.HasModifiedSource())
	{
		return Result<void>::Failure("Save or discard source asset edits before opening another project");
	}
	if (assetImporterInspector && assetImporterInspector->HasModified())
	{
		return Result<void>::Failure("Apply or Revert the current importer settings before changing projects");
	}
	if (scriptIdeJob.valid() || scriptEditorJob.valid())
	{
		return Result<void>::Failure("Wait for the script IDE request before changing projects");
	}
	if (assetImportJob.valid() || assetScanJob.valid())
	{
		return Result<void>::Failure("Wait for asset import/discovery before changing projects");
	}

	if (scriptCheckJob.valid() && scriptCheckJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
	{
		return Result<void>::Failure("Wait for script discovery to finish before changing projects");
	}
	if (scriptBuildJob.valid() && scriptBuildJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
	{
		return Result<void>::Failure("Wait for script compilation to finish before changing projects");
	}
	if (play.Active())
	{
		return Result<void>::Failure("Stop Play mode before changing projects");
	}
	if (documents && documents->Current() && documents->Current()->Dirty())
	{
		return Result<void>::Failure("Close or save the dirty document before changing projects");
	}

	auto opened = AssetImportPipeline::OpenEditingProject(root, package);
	if (!opened)
	{
		return Result<void>::Failure(opened.error);
	}
	auto openedWorkspace = std::move(opened.value);
	auto documentsResult = EditorDocuments::Create(*openedWorkspace);
	if (!documentsResult)
	{
		return Result<void>::Failure(documentsResult.error);
	}
	// Release private preview graphs before their project and script services.
	const bool hadPreview = assetPreview != nullptr;
	assetPreview.reset();
	if (textureImportView && gui)
	{
		textureImportView->Close(*gui);
	}
	textureImportView.reset();
	modelImportView.reset();
	assetImporterInspector.reset();
	pendingImporterSelection.reset();
	assetInspectorPanel.Reset();
	shaderImportView.reset();
	if (managedHost && editingScriptSession)
	{
		auto closed = managedHost->CloseScriptSession(editingScriptSession);
		editingScriptSession = 0;
		editingScriptServices.reset();
		if (!closed)
		{
			return closed;
		}
	}
	if (project)
	{
		for (const auto& fallback : managedEditorFallbacks)
		{
			project->componentEditors.ReplaceEditor(fallback.first, fallback.second);
		}
		for (const String& type : registeredScriptComponentTypes)
		{
			project->componentEditors.UnregisterType(type);
		}
	}
	managedExtensions.clear();
	managedOpenWindows.clear();
	managedEditorFallbacks.clear();
	registeredScriptComponentTypes.clear();
	activeEditorTool.clear();
	pendingManagedAsset = {};
	pendingRunDocument = {};
	requestRun = false;
	runAfterScriptBuild = false;
	ConfigureEngineFileSystem(std::make_shared<VirtualFileSystem>(openedWorkspace->ContentFiles()));
	documents = std::move(documentsResult.value);
	if (hadPreview)
	{
		assetPreview = std::make_unique<AssetPreviewPanel>(device, *gui);
	}
	workspace = std::move(openedWorkspace);
	panels = {};
	auto loadedPanelState = panels.Load(workspace.get());
	if (!loadedPanelState)
	{
		workspaceError = loadedPanelState.error;
	}
	hierarchy.ClearSelection();
	displayedSceneId = {};
	selectionContext.Clear(true);
	selectionContext.beforeChange = [this](const EditorSelectionContext& next)
	{ return BeforeImporterSelection(next); };
	projectBrowser = ProjectBrowserModel{};
	projectBrowserPanel.Reset();
	auto browserRefreshed = projectBrowser.Refresh(*workspace);
	if (!browserRefreshed)
	{
		return browserRefreshed;
	}
	if (managedHost)
	{
		managedHost->SetFilesystem(workspace->ContentFiles());
	}
	scriptCheckJob = {};
	ideGenerationRequested = false;
	ideOpenRequested = false;
	ideSource = {};
	scriptDiagnostics.clear();
	scriptIdeStatus.clear();
	observedScriptSources.clear();
	scriptBuildService.reset();
	if (package.empty() && workspace->Database())
	{
		auto service = ScriptBuildService::OpenProject(workspace->Database()->Filesystem());
		if (service)
		{
			scriptBuildService = std::move(service.value);
			ideGenerationRequested = true;
		}
		else
		{
			scriptBuildStatus = service.error;
		}
	}
	activeEditorTool.clear();
	workspaceError.clear();
	URSA_LOG_INFO("Editor", "Opened project " + PathToUrsaString(workspace->ProjectRoot()));
	return {};
}

String EditorApplication::MainWindowTitle() const
{
	String title;
	if (workspace)
	{
		title = PathToUrsaString(workspace->ProjectRoot().filename()) + " - ";
	}
	const auto* current = documents ? documents->Current() : nullptr;
	String documentName = current ? current->Path().FileName() : String("Untitled");
	const auto extension = documentName.find_last_of('.');
	if (extension != String::npos)
	{
		documentName.resize(extension);
	}
	title += documentName.empty() ? "Untitled" : documentName;
	if (current && current->Dirty())
	{
		title += "*";
	}
	return title + " - " + editorProductName + " (" URSA_EDITOR_VERSION ")";
}

Result<void> EditorApplication::DecodeWindowIcon(const UInt8* encoded, Size size)
{
	if (!encoded || !size || size > static_cast<Size>(std::numeric_limits<int>::max()))
	{
		return Result<void>::Failure("Window icon image is empty or too large");
	}
	int width = 0;
	int height = 0;
	int channels = 0;
	std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
	    stbi_load_from_memory(encoded, static_cast<int>(size), &width, &height, &channels, STBI_rgb_alpha),
	    stbi_image_free);
	if (!pixels)
	{
		return Result<void>::Failure("Cannot decode window icon image");
	}
	Vector<UInt8> decoded(pixels.get(), pixels.get() + static_cast<Size>(width) * height * 4);
	if (window)
	{
		auto applied = window->SetIcon(static_cast<UInt32>(width), static_cast<UInt32>(height), decoded);
		if (!applied)
		{
			return applied;
		}
	}
	windowIconWidth = static_cast<UInt32>(width);
	windowIconHeight = static_cast<UInt32>(height);
	windowIconPixels = std::move(decoded);
	return {};
}

Result<void> EditorApplication::SetWindowIcon(const std::filesystem::path& path)
{
	std::ifstream input(path, std::ios::binary | std::ios::ate);
	const auto size = input.tellg();
	if (!input || size <= 0 || size > std::numeric_limits<int>::max())
	{
		return Result<void>::Failure("Cannot read window icon: " + PathToUrsaString(path));
	}
	Vector<UInt8> encoded(static_cast<Size>(size));
	input.seekg(0);
	if (!input.read(reinterpret_cast<char*>(encoded.data()), static_cast<std::streamsize>(size)))
	{
		return Result<void>::Failure("Cannot read window icon: " + PathToUrsaString(path));
	}
	return DecodeWindowIcon(encoded.data(), encoded.size());
}

Result<void> EditorApplication::Run(Ursa::UInt32 width, Ursa::UInt32 height, const String& title, bool visible,
                                    Ursa::UInt32 frameLimit)
{
	editorProductName = title;
	if (windowIconPixels.empty())
	{
		auto decoded = DecodeWindowIcon(editorIconPng, sizeof(editorIconPng));
		if (!decoded)
		{
			return decoded;
		}
	}
	auto windowResult = Window::Create(width, height, MainWindowTitle(), false);
	if (!windowResult)
	{
		return Result<void>::Failure(windowResult.error);
	}
	window = std::move(windowResult.value);
	auto applied = window->SetIcon(windowIconWidth, windowIconHeight, windowIconPixels);
	if (!applied)
	{
		window.reset();
		return applied;
	}
	if (visible)
	{
		window->Show();
	}
	Rendering::WindowCaptureScope captureScope(frameCapture, "Editor");

	Rhi::DeviceDesc deviceDesc;
	deviceDesc.window = window;
#ifndef NDEBUG
	deviceDesc.validation = true;
#endif
	auto deviceResult = Rhi::CreateDevice(deviceDesc);
	if (!deviceResult)
	{
		window.reset();
		return Result<void>::Failure(deviceResult.error);
	}
	device = std::move(deviceResult.value);

	auto swapchainResult = device->CreateSwapchain({});
	if (!swapchainResult)
	{
		device.reset();
		window.reset();
		return Result<void>::Failure(swapchainResult.error);
	}
	swapchain = std::move(swapchainResult.value);

	auto guiResult =
	    ImGuiBridge::Create(device, window, workspace ? PathToUrsaString(workspace->ProjectRoot()) : String{});
	if (!guiResult)
	{
		swapchain.reset();
		device.reset();
		window.reset();
		return Result<void>::Failure(guiResult.error);
	}
	gui = std::move(guiResult.value);
	gui->SetRuntimeInputOwner(
	    [this](Window* source, const WindowEvent& event)
	    {
		    if (!play.Active() || !viewportFocused || !runtimeGuiAccepted || !play.GuiSession().HasKeyboardFocus())
		    {
			    return false;
		    }
		    auto inputWindow = gui->InputWindowForViewport(sceneViewPanel ? sceneViewPanel->GameViewport() : nullptr);
		    if (source != (inputWindow ? inputWindow.get() : window.get()))
		    {
			    return false;
		    }
		    // Modifiers and P retain the Editor Run/Pause shortcuts. Runtime text
		    // and navigation keys (notably Tab) must not activate Game toolbar fields.
		    return event.type == WindowEventType::Character ||
		           ((event.type == WindowEventType::KeyPressed || event.type == WindowEventType::KeyReleased) &&
		            event.key != Key::P && event.key != Key::LeftControl && event.key != Key::RightControl &&
		            event.key != Key::LeftShift && event.key != Key::RightShift && event.key != Key::LeftAlt &&
		            event.key != Key::RightAlt && event.key != Key::LeftSuper && event.key != Key::RightSuper);
	    });
	dockLayoutInitialized = gui->HasSavedLayout();
	assetPreview = std::make_unique<AssetPreviewPanel>(device, *gui);
	auto scenePanelResult = SceneViewPanel::Create(device, *gui);
	if (!scenePanelResult)
	{
		assetPreview.reset();
		gui.reset();
		swapchain.reset();
		device.reset();
		window.reset();
		return Result<void>::Failure(scenePanelResult.error);
	}
	sceneViewPanel = std::move(scenePanelResult.value);
	if (workspace && workspace->BuiltinDatabase())
	{
		auto initialImport = importQueue.Start(workspace->ProjectRoot());
		while (initialImport.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready)
		{
			window->PollEvents();
			if (window->ShouldClose())
			{
				initialImport.wait();
				return {};
			}
			if (!window->FramebufferWidth() || !window->FramebufferHeight())
			{
				window->WaitEvents();
				continue;
			}
			auto drawn = gui->BeginFrame(1.f / 60.f, window->Width(), window->Height(), window->FramebufferWidth(),
			                             window->FramebufferHeight());
			if (drawn)
			{
				ImGui::Begin("Importing project assets");
				const auto progress = importQueue.Progress();
				ImGui::ProgressBar(
				    progress.total ? static_cast<float>(progress.done) / static_cast<float>(progress.total) : 0.f);
				ImGui::TextUnformatted(progress.path.c_str());
				ImGui::TextDisabled("Preparing resources and script content in project Library...");
				ImGui::End();
				drawn = gui->EndFrame();
			}
			if (drawn)
			{
				drawn = PresentGuiFrame(false);
			}
			if (!drawn)
			{
				initialImport.wait();
				return drawn;
			}
		}
		auto prepared = initialImport.get();
		if (prepared)
		{
			auto refreshed = workspace->Refresh();
			if (refreshed)
			{
				refreshed = workspace->Database()->ReloadImports();
			}
			if (refreshed)
			{
				refreshed = workspace->BuiltinDatabase()->ReloadImports();
			}
			if (!refreshed)
			{
				return refreshed;
			}
		}
		if (!prepared)
		{
			URSA_LOG_ERROR("Assets", prepared.error);
			workspaceError = prepared.error;
		}
		else
		{
			workspace->SetImportRuleDescriptions(prepared.value.rules);
			auto assigned = workspace->SetRuntimeContentView(prepared.value.runtimeFiles);
			if (!assigned)
			{
				return assigned;
			}
			ConfigureEngineFileSystem(std::make_shared<VirtualFileSystem>(workspace->ContentFiles()));
			if (managedHost)
			{
				managedHost->SetFilesystem(workspace->ContentFiles());
			}
			auto refreshed = documents->RefreshResources();
			if (!refreshed)
			{
				return refreshed;
			}
		}
	}

	if (workspace && workspace->BuiltinDatabase())
	{
		auto signature = AssetImportPipeline::SourceFingerprint(*workspace);
		if (signature)
		{
			observedAssetSources = signature.value;
		}
	}
	auto focused = window->Subscribe(
	    [this](const WindowEvent& event)
	    {
		    if (autoRefreshAssets && event.type == WindowEventType::Focused && event.focused)
		    {
			    nextAssetScan = {};
		    }
		    if (event.type == WindowEventType::FilesDropped && !event.paths.empty())
		    {
			    pendingProjectBrowserFileDrops.push_back({event.x, event.y, event.paths});
		    }
	    });
	if (focused)
	{
		assetFocusSubscription = focused.value;
	}

	project = std::make_unique<EditorProject>();
	auto result = RegisterBuiltinComponents(project->components);
	if (result)
	{
		result = RegisterBuiltinComponentEditors(project->componentEditors);
	}
	if (result && projectSetup)
	{
		result = projectSetup(*project);
	}
	if (result && scriptBuildService)
	{
		auto scriptTypes = RegisterScriptComponentTypes();
		if (!scriptTypes)
		{
			scriptBuildStatus = scriptTypes.error;
		}
	}
	if (result)
	{
		for (const auto& descriptor : project->componentEditors.Types())
		{
			if (registeredScriptComponentTypes.count(descriptor.type))
			{
				continue;
			}
			const auto* codec = project->components.Find(descriptor.type);
			if (!codec || codec->version != descriptor.version)
			{
				result = Result<void>::Failure("Component type descriptor has no matching persistence type/version: " +
				                               descriptor.type);
				break;
			}
		}
	}
	if (result)
	{
		result = OnStart();
	}
	auto previous = std::chrono::steady_clock::now();
	if (result)
	{
		frameCapture.ReadyWindowCapture();
	}
	const auto startupPlayDeadline = previous + std::chrono::seconds(60);
	Ursa::UInt32 frames = 0;
	while (result)
	{
		window->PollEvents();
		frameCapture.PollWindowCapture();
		if (window->ShouldClose() && HasActiveReferencePickerSession(gui ? gui->Context() : nullptr))
		{
			RequestCancelReferencePickerSessions(gui ? gui->Context() : nullptr, [this] { window->RequestClose(); });
			window->CancelClose();
		}
		if (window->ShouldClose() && assetInspectorPanel.HasModifiedSource())
		{
			exitAfterInspectorPrompt = true;
			EditorSelectionContext next;
			BeforeImporterSelection(next);
			window->CancelClose();
		}
		if (window->ShouldClose() && documents && documents->Current() && documents->Current()->Dirty() &&
		    !exitRequested)
		{
			exitRequested = true;
			auto closing = documents->RequestClose();
			if (!closing)
			{
				result = closing;
				break;
			}
			window->CancelClose();
		}
		if (exitRequested && documents && !documents->PromptPending())
		{
			if (documents->Current())
			{
				exitRequested = false;
			}
			else
			{
				window->RequestClose();
			}
		}
		if (window->ShouldClose())
		{
			break;
		}
		// Keep building the shared ImGui frame while the host window is minimized. The main
		// swapchain may have no acquired image, but detached platform windows still need input,
		// UI updates, and rendering. PresentGuiFrame() skips the unavailable host target and
		// continues through ImGuiBridge::RenderPlatformWindows().
		Memory::TemporaryScope frameMemory;
		URSA_PROFILE_SCOPE("Editor.Frame");
		FinishAssetJobs();

		const auto now = std::chrono::steady_clock::now();
		const Ursa::Float32 deltaSeconds = std::chrono::duration<Ursa::Float32>(now - previous).count();
		previous = now;
		{
			URSA_PROFILE_SCOPE("Editor.BeginFrame");
			const Ursa::UInt32 logicalWidth = window->Width() ? window->Width() : width;
			const Ursa::UInt32 logicalHeight = window->Height() ? window->Height() : height;
			result = gui->BeginFrame(deltaSeconds, logicalWidth, logicalHeight, window->FramebufferWidth(),
			                         window->FramebufferHeight());
		}
		if (result)
		{
			URSA_PROFILE_SCOPE("Editor.OnFrame");
			result = OnFrame(deltaSeconds);
		}
		if (result)
		{
			URSA_PROFILE_SCOPE("Editor.BuildGui");
			result = OnGui();
		}
		if (startupPlay && play.Active())
		{
			startupPlay = false;
		}
		if (startupPlay && std::chrono::steady_clock::now() >= startupPlayDeadline)
		{
			result = Result<void>::Failure("Startup Play did not become active: " + scriptBuildStatus + inspectorError);
		}
		const auto rawGameEvents = gui->DrainInputEvents();
		const auto playDelta = PlayFrameDelta(deltaSeconds);
		if (result && play.Active() && playDelta)
		{
			URSA_PROFILE_SCOPE("Editor.PlayModeUpdate");
			auto inputWindow =
			    gui->InputWindowForViewport(sceneViewPanel ? sceneViewPanel->GameViewport() : focusedGameViewport);
			Window* playWindow = inputWindow ? inputWindow.get() : window.get();
			const ImGuiIO& editorIo = ImGui::GetIO();
			// ImGui may keep keyboard capture for Game's own window navigation
			// after a mouse release. Only active Editor items own that input.
			const auto* navigationWindow = ImGui::GetCurrentContext()->NavWindow;
			const bool gameWindowCapture = navigationWindow && ImGui::GetActiveID() == navigationWindow->MoveId;
			const bool gameImageCapture = sceneViewPanel && sceneViewPanel->GameInputControlId() &&
			                              ImGui::GetActiveID() == sceneViewPanel->GameInputControlId();
			const bool gameNavigationOnly =
			    viewportFocused && (!ImGui::IsAnyItemActive() || gameWindowCapture || gameImageCapture);
			const bool editorInputCaptured = EditorInputBlocksPlay(
			    editorIo.WantCaptureKeyboard, editorIo.WantTextInput, ImGui::GetDragDropPayload() != nullptr,
			    ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel),
			    gameNavigationOnly);
			const auto physical = CapturePlayInput(*playWindow);
			FrameInput input = SelectPlayInput(physical, viewportFocused, editorInputCaptured);
			Result<void> ticked;
			auto services = std::static_pointer_cast<ManagedPlaySessionState>(play.ServiceOwner());
			const auto layout = sceneViewPanel ? sceneViewPanel->GameLayout() : ViewportLayout{};
			const bool drawable = layout.visible && layout.targetPixels.width && layout.targetPixels.height;
			const auto sceneBoundary = [&]() -> Result<bool>
			{
				if (!services || !services->sceneApi || !services->scriptRuntime)
				{
					return Result<bool>::Success(false);
				}
				if (!services->sceneManager)
				{
					auto builds =
					    ReadSceneBuildSettings(workspace->Index().Filesystem(), workspace->SourceAssetResolver());
					if (!builds)
					{
						return Result<bool>::Failure(builds.error);
					}
					const auto* author = documents->Current();
					BuildScene initial;
					if (author)
					{
						auto configured = builds.value.Resolve(author->Path().ToString());
						if (configured)
						{
							initial = std::move(configured.value);
						}
						else
						{
							String name = author->Path().FileName();
							if (name.size() > 10)
							{
								name.resize(name.size() - 10);
							}
							initial = {{author->Id(), 0}, name, author->Path(), -1};
						}
					}
					services->sceneManager = std::make_unique<RuntimeSceneManager>(
					    *play.GetScene(), *play.Resources(), std::move(builds.value), std::move(initial));
					services->sceneApi->SetSceneManager(services->sceneManager.get());
					auto* state = services.get();
					services->sceneManager->validateCandidate = [state](Scene& candidate)
					{ return state->scriptRuntime->ValidateCandidate(candidate); };
					services->sceneManager->invalidateOldObjects = [state]()
					{ return state->sceneApi->InvalidateSceneObjects(); };
					services->sceneManager->notify = [state](const RuntimeScene& info, bool loaded)
					{
						return state->host->NotifySceneChange(state->sessionId, info,
						                                      state->sceneApi->SessionIdentity(), loaded);
					};
					services->sceneManager->cancelInput = [this, state]()
					{
						runtimeGuiInput.Cancel();
						if (state->guiCanvas)
						{
							state->guiCanvas->Discard();
						}
						auto gameWindow =
						    gui->InputWindowForViewport(sceneViewPanel ? sceneViewPanel->GameViewport() : nullptr);
						play.ResetAfterSceneLoad(CapturePlayInput(*(gameWindow ? gameWindow : window)));
					};
				}
				if (!services->sceneInitialized)
				{
					auto initialized = services->sceneManager->Initialize(play.SceneContext(playWindow, input));
					if (!initialized)
					{
						return Result<bool>::Failure(initialized.error);
					}
					services->sceneInitialized = true;
					return Result<bool>::Success(false);
				}
				if (!drawable || !services->sceneManager->IsLoading())
				{
					return Result<bool>::Success(false);
				}
				auto activated = services->sceneManager->ActivatePending(play.SceneContext(playWindow, input));
				previous = std::chrono::steady_clock::now();
				return activated;
			}();
			if (!sceneBoundary)
			{
				ticked = Result<void>::Failure(sceneBoundary.error);
			}
			const bool accepted = sceneBoundary && !sceneBoundary.value && drawable && input.focused &&
			                      !sceneViewPanel->GameGestureCaptured();
			if (!accepted)
			{
				input.focused = false;
				runtimeGuiInput.Cancel();
				play.CancelGuiInput(physical);
			}
			else
			{
				const auto [windowX, windowY] = playWindow->Position();
				const bool desktop = (editorIo.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) != 0;
				const ViewportPoint pointOnScreen{physical.mouseX + (desktop ? windowX : 0),
				                                  physical.mouseY + (desktop ? windowY : 0)};
				input.mouseX =
				    (pointOnScreen.x - layout.displayRect.x) * layout.targetPixels.width / layout.displayRect.width;
				input.mouseY =
				    (pointOnScreen.y - layout.displayRect.y) * layout.targetPixels.height / layout.displayRect.height;
				input.pointerActive =
				    playWindow->CursorCaptured() || ScreenToViewportPixel(pointOnScreen, layout).has_value();
				if (!runtimeGuiAccepted && playWindow)
				{
					runtimeGuiInput.SynchronizeModifiers(*playWindow);
				}
				bool pointerSequence = play.GuiSession().HasPointerCapture();
				for (const auto& raw : rawGameEvents)
				{
					if (raw.window.get() != playWindow)
					{
						continue;
					}
					const auto mapped = ScreenToViewportPixel({raw.screenX, raw.screenY}, layout);
					const bool pointerEvent = raw.event.type == WindowEventType::MousePressed ||
					                          raw.event.type == WindowEventType::MouseReleased ||
					                          raw.event.type == WindowEventType::CursorMoved ||
					                          raw.event.type == WindowEventType::Scrolled;
					if (pointerEvent && !mapped && !pointerSequence && !playWindow->CursorCaptured())
					{
						continue;
					}
					if (raw.event.type == WindowEventType::MousePressed && mapped)
					{
						pointerSequence = true;
					}
					Gui::Point point{
					    (raw.screenX - layout.displayRect.x) * layout.targetPixels.width / layout.displayRect.width,
					    (raw.screenY - layout.displayRect.y) * layout.targetPixels.height / layout.displayRect.height};
					auto event = raw.event;
					if (event.type == WindowEventType::CursorMoved)
					{
						event.x = point.x;
						event.y = point.y;
					}
					runtimeGuiInput.Push(event, point);
					if (raw.event.type == WindowEventType::MouseReleased)
					{
						pointerSequence = false;
					}
				}
			}
			runtimeGuiAccepted = accepted;
			if (runtimeGuiInput.TakeFocusLost())
			{
				play.CancelGuiInput(physical);
			}
			if (services && drawable)
			{
				if (!services->guiCanvas)
				{
					auto files = OpenEngineFileSystem();
					if (!files)
					{
						ticked = Result<void>::Failure(files.error);
					}
					else
					{
						auto canvas = Gui::Canvas::Create(device, files.value);
						if (!canvas)
						{
							ticked = Result<void>::Failure(canvas.error);
						}
						else
						{
							services->guiCanvas = std::move(canvas.value);
						}
					}
				}
				if (ticked)
				{
					play.GuiSession().measureText = [canvas = std::weak_ptr(services->guiCanvas)](const String& text)
					{
						auto owner = canvas.lock();
						if (!owner)
						{
							throw std::logic_error("Runtime GUI font session is closed");
						}
						return owner->MeasureText(text);
					};
					play.GuiSession().readClipboard = [inputWindow, owner = window]()
					{ return (inputWindow ? inputWindow : owner)->ClipboardText(); };
					play.GuiSession().writeClipboard = [inputWindow, owner = window](const String& value)
					{ (inputWindow ? inputWindow : owner)->SetClipboardText(value); };
					const Gui::Point size{Float32(layout.targetPixels.width), Float32(layout.targetPixels.height)};
					ticked = play.TickGui(sceneBoundary && sceneBoundary.value ? 0.f : *playDelta, playWindow, input,
					                      runtimeGuiInput.Drain(), size);
					if (ticked)
					{
						ticked = services->guiCanvas->Build(play.GuiSession(), size);
					}
				}
			}
			else
			{
				if (services && services->guiCanvas)
				{
					services->guiCanvas->Discard();
				}
				runtimeGuiInput.Cancel();
				if (ticked)
				{
					ticked = play.Tick(*playDelta, playWindow, input);
				}
			}
			if (!ticked)
			{
				inspectorError = ticked.error;
				play.Stop();
				if (documents && documents->Current())
				{
					auto draft = documents->Current()->Payload<SceneDraft>();
					auto selected = draft && editSelectionBeforePlay
					                    ? draft->GetScene().GameObjectById(editSelectionBeforePlay)
					                    : Result<GameObject::Ptr>::Failure("No pre-play selection");
					if (selected)
					{
						hierarchy.Select(draft->GetScene(), selected.value);
					}
					else
					{
						hierarchy.ClearSelection();
					}
				}
				selectionContext = selectionBeforePlay;
				selectionBeforePlay = {};
				editSelectionBeforePlay = {};
				documents->SetSaveBlocked(false);
				viewportFocused = false;
			}
		}
		// The startup script build creates the editing render services asynchronously.
		const bool awaitingRenderer = !play.Active() && !editingScriptSession && scriptBuildJob.valid();
		if (result && !awaitingRenderer && sceneViewPanel && documents && documents->Current())
		{
			auto draft = documents->Current()->Payload<SceneDraft>();
			if (draft)
			{
				EditorRenderViewport renderViewport =
				    [this](Scene& renderScene, const std::shared_ptr<Rendering::RenderTextureResource>& target,
				           std::optional<Rendering::CameraType> cameraFilter,
				           std::optional<Rendering::CameraData> cameraOverride)
				{
					Vector<ResourceId> excludedObjects;
					if (cameraFilter == Rendering::CameraType::SceneView)
					{
						excludedObjects = hierarchy.SceneVisibilityExclusions(renderScene);
					}
					return RenderManagedViewport(renderScene, target, cameraFilter, std::move(cameraOverride),
					                             std::move(excludedObjects));
				};
				auto rendered = sceneViewPanel->RenderPending(*draft, play, renderViewport);
				if (!rendered)
				{
					inspectorError = rendered.error;
				}
				else if (inspectorError.rfind("Scene viewport render failed:", 0) == 0 ||
				         inspectorError.rfind("Game viewport render failed:", 0) == 0)
				{
					inspectorError.clear();
				}
			}
		}
		if (result)
		{
			if (assetPreview)
			{
				// A GUI callback may minimize the window after recording this frame's Preview commands.
				if (window->Minimized() || window->FramebufferWidth() == 0 || window->FramebufferHeight() == 0)
				{
					result = assetPreview->BeginFrame();
				}
				if (result)
				{
					result = assetPreview->RenderPending(
					    deltaSeconds,
					    [this](Scene& scene, const std::shared_ptr<Rendering::RenderTextureResource>& target,
					           std::optional<Rendering::CameraType> filter, std::optional<Rendering::CameraData> camera)
					    { return RenderManagedViewport(scene, target, filter, std::move(camera)); });
				}
				if (result)
				{
					result = RenderReferencePickerPreviews(
					    deltaSeconds,
					    [this](Scene& scene, const std::shared_ptr<Rendering::RenderTextureResource>& target,
					           std::optional<Rendering::CameraType> filter, std::optional<Rendering::CameraData> camera)
					    { return RenderManagedViewport(scene, target, filter, std::move(camera)); });
				}
			}
			URSA_PROFILE_SCOPE("Editor.EndFrame");
			if (result)
			{
				result = gui->EndFrame();
			}
		}
		if (!result)
		{
			break;
		}

		{
			URSA_PROFILE_SCOPE("Editor.RenderPreparation");
			result = PresentGuiFrame(!startupPlay);
			if (result)
			{
				URSA_PROFILE_FRAME("Editor");
			}
			if (!startupPlay && frameLimit && ++frames >= frameLimit)
			{
				break;
			}
			if (window->Minimized() || window->FramebufferWidth() == 0 || window->FramebufferHeight() == 0)
			{
				window->WaitEventsTimeout(1.0 / 120.0);
			}
		}
	}

	frameCapture.StopWindowCapture();
	const auto idle = device->WaitIdle();
	FinishScriptJobs();
	play.Stop();
	if (documents)
	{
		documents->SetSaveBlocked(false);
	}
	OnStop();
	assetPreview.reset();
	if (textureImportView && gui)
	{
		textureImportView->Close(*gui);
	}
	textureImportView.reset();
	modelImportView.reset();
	if (managedHost && editingScriptSession)
	{
		auto closed = managedHost->CloseScriptSession(editingScriptSession);
		if (!closed)
		{
			URSA_LOG_ERROR("Script", closed.error);
		}
		editingScriptSession = 0;
	}
	editingScriptServices.reset();
	scriptBuildService.reset();
	if (assetImporterInspector)
	{
		const auto retained = assetImporterInspector->SaveRecovery();
		if (!retained)
		{
			URSA_LOG_ERROR("Importer", retained.error);
		}
	}
	assetImporterInspector.reset();
	pendingImporterSelection.reset();
	assetInspectorPanel.Reset();
	selectionContext.beforeChange = {};
	documents.reset();
	workspace.reset();
	projectBrowser = ProjectBrowserModel{};
	projectBrowserPanel.Reset();
	selectionContext.Clear();
	hierarchy.ClearSelection();
	sceneViewPanel.reset();
	if (assetImportJob.valid())
	{
		assetImportJob.wait();
	}
	if (assetScanJob.valid())
	{
		assetScanJob.wait();
	}
	if (assetFocusSubscription)
	{
		window->Unsubscribe(assetFocusSubscription);
		assetFocusSubscription = 0;
	}
	gui.reset();
	project.reset();
	swapchain.reset();
	device.reset();
	window.reset();
	return result ? (idle ? frameCapture.Finish() : idle) : result;
}

Result<void> EditorApplication::PresentGuiFrame(bool capture)
{
	Result<void> result;
	auto acquired = swapchain->Acquire();
	if (!acquired)
	{
		result = Result<void>::Failure(acquired.error);
		return result;
	}
	if (!acquired.value.texture)
	{
		return gui->RenderPlatformWindows();
	}

	auto command = device->CreateCommandList();
	if (!command)
	{
		result = Result<void>::Failure(command.error);
		return result;
	}
	result = command.value->Begin();
	if (result)
	{
		result = command.value->Barrier(acquired.value.texture, acquired.value.initialState,
		                                Rhi::ResourceState::ColorAttachment);
	}
	Rhi::RenderTarget target;
	target.color = acquired.value.texture;
	if (result)
	{
		result = command.value->BeginRendering(target);
	}
	if (result)
	{
		auto editorRegion = Rhi::DebugRegionScope::Begin(*command.value, "Editor UI");
		if (!editorRegion)
		{
			result = Result<void>::Failure(editorRegion.error);
		}
		else
		{
			result = gui->Record(command.value, swapchain->Format(), acquired.value.texture->desc.width,
			                     acquired.value.texture->desc.height);
			auto ended = editorRegion.value.Close();
			if (result && !ended)
			{
				result = std::move(ended);
			}
		}
	}
	if (result)
	{
		result = command.value->EndRendering();
	}
	if (result)
	{
		result = command.value->Barrier(acquired.value.texture, Rhi::ResourceState::ColorAttachment,
		                                Rhi::ResourceState::Present);
	}
	if (result)
	{
		result = command.value->End();
	}
	Rhi::FencePtr submittedFence;
	if (result)
	{
		auto submitted = device->Submit(command.value, swapchain);
		if (!submitted)
		{
			result = Result<void>::Failure(submitted.error);
		}
		else
		{
			submittedFence = std::move(submitted.value);
		}
	}
	if (result)
	{
		result = frameCapture.Capture(device, acquired.value.texture, Rhi::ResourceState::Present, capture);
	}
	if (result)
	{
		result = swapchain->Present();
	}
	if (result)
	{
		result = submittedFence->Wait();
	}
	if (result)
	{
		result = gui->RenderPlatformWindows();
	}
	return result;
}
} // namespace Ursa::Editor
