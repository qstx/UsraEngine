#include <Application/EditorApplication.hpp>
#include <ScriptableAssets/ScriptableAssetFile.hpp>
#include <Core/StringInterop.hpp>
#include <Core/Log.hpp>
#include <Ui/EditorIcons.hpp>
#include <Assets/SceneDraft.hpp>
#include <Application/EditorManagedSessions.hpp>
#include <Gui/GuiCanvas.hpp>
#include <Assets/MaterialDraft.hpp>
#include <Assets/TextureDraft.hpp>
#include <Inspector/SceneInspectorPanel.hpp>
#include <Inspector/ReferencePicker.hpp>
#include <Ui/ImGuiInspectorUI.hpp>
#include <Rendering/Pipeline/GraphicsSettings.hpp>
#include <Scene/RenderingComponents.hpp>
#include <Scripting/ScriptBehaviourComponent.hpp>
#include <Vfs/AssetRoots.hpp>
#include <Core/Profiler.hpp>
#include <Core/Memory/LinearAllocator.hpp>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>
#include <cstdio>
#include <cctype>

namespace Ursa::Editor
{
namespace
{
Float32 EditorToolbarHeight()
{
	return Icons::ToolbarButtonSize() + 2.f * ImGui::GetStyle().WindowPadding.y;
}

String ProjectSettingsKey(const std::filesystem::path& projectRoot)
{
	const std::string normalized = ToStdString(PathToUrsaString(projectRoot.lexically_normal()));
	UInt64 hash = 14695981039346656037ull;
	for (unsigned char value : normalized)
	{
		hash ^= static_cast<UInt64>(std::tolower(value));
		hash *= 1099511628211ull;
	}
	char text[17]{};
	std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(hash));
	return ToUrsaString(text);
}

bool HasManagedScriptComponent(Scene& scene)
{
	Vector<GameObject::Ptr> pending = scene.RootGameObjects();
	while (!pending.empty())
	{
		GameObject::Ptr object = std::move(pending.back());
		pending.pop_back();
		for (const auto& child : object->Children())
		{
			pending.push_back(child);
		}
		for (ComponentId id : scene.ComponentsOf(object).value)
		{
			if (dynamic_cast<Scripting::ScriptBehaviourComponent*>(scene.GetComponent(id)))
			{
				return true;
			}
		}
	}
	return false;
}
} // namespace

Result<bool> EditorApplication::DrawAssetExtension(ManagedEditorContext& context)
{
	if (!context.openAsset)
	{
		context.openAsset = [this](const VirtualPath& path)
		{
			pendingManagedAsset = path;
			return Result<void>{};
		};
	}
	const String target =
	    context.importerInspector ? "importer:" + context.importerInspector->Identity() : context.targetIdentity;
	const auto found =
	    std::find_if(managedExtensions.begin(), managedExtensions.end(), [&](const auto& extension)
	                 { return extension.kind == ManagedExtensionKind::Inspector && extension.target == target; });
	if (found == managedExtensions.end())
	{
		return Result<bool>::Success(false);
	}
	if (!managedHost || !editingScriptSession || managedHost->IsSessionFaulted())
	{
		return Result<bool>::Failure("The registered asset Inspector's editing session is unavailable");
	}
	ConfigureAssetPreview(context);
	if (assetPreview)
	{
		const auto drawn = assetPreview->DrawExtensionInspector(found->id, context);
		if (drawn)
		{
			return *drawn;
		}
	}
	const auto invoked = InvokeManagedEditorExtension(*managedHost, editingScriptSession, found->id, context);
	return invoked ? Result<bool>::Success(true) : Result<bool>::Failure(invoked.error);
}

void EditorApplication::ConfigureAssetPreview(ManagedEditorContext& context)
{
	ConfigureReferencePreviewFactory(context);
	if (!assetPreview || !managedHost || !editingScriptSession || managedHost->IsSessionFaulted())
	{
		return;
	}
	const String target =
	    context.importerInspector ? "importer:" + context.importerInspector->Identity() : context.targetIdentity;
	const auto found = std::find_if(managedExtensions.begin(), managedExtensions.end(), [&](const auto& item)
	                                { return item.kind == ManagedExtensionKind::Inspector && item.target == target; });
	if (found == managedExtensions.end())
	{
		return;
	}
	const std::weak_ptr<Scripting::DotNetHost> weakHost = managedHost;
	const auto session = editingScriptSession;
	const auto id = found->id;
	assetPreview->ConfigureExtension(
	    id,
	    [weakHost, session, id](UInt64 instance, Scripting::ManagedPreviewPhase phase, const ViewportRect& rect,
	                            ManagedEditorContext& previewContext)
	    {
		    const auto host = weakHost.lock();
		    return host ? InvokeManagedEditorPreview(*host, session, id, instance, phase, rect, previewContext)
		                : Result<Scripting::ManagedPreviewResult>::Failure("Preview script environment is closed");
	    },
	    context);
}

void EditorApplication::ConfigureReferencePreviewFactory(ManagedEditorContext& context)
{
	context.createReferencePreview =
	    [this](const AssetPreviewTarget& target) -> Result<std::shared_ptr<AssetPreviewExtension>>
	{
		if (!managedHost || !editingScriptSession || managedHost->IsSessionFaulted() || !workspace)
		{
			return Result<std::shared_ptr<AssetPreviewExtension>>::Failure(
			    "Managed Preview environment is unavailable");
		}
		String targetIdentity;
		if (target.custom && !target.customTypeId.empty())
		{
			targetIdentity = "asset:" + target.customTypeId;
		}
		else
		{
			switch (target.kind)
			{
				case AssetPreviewKind::Material:
					targetIdentity = "asset:ursa.Material";
					break;
				case AssetPreviewKind::Texture:
					targetIdentity = "asset:ursa.Texture";
					break;
				case AssetPreviewKind::Mesh:
					targetIdentity = "asset:ursa.Mesh";
					break;
				case AssetPreviewKind::Prefab:
					targetIdentity = "asset:ursa.Prefab";
					break;
				case AssetPreviewKind::Model:
					targetIdentity = "asset:ursa.Model";
					break;
				default:
					return Result<std::shared_ptr<AssetPreviewExtension>>::Success({});
			}
		}
		const auto descriptor =
		    std::find_if(managedExtensions.begin(), managedExtensions.end(), [&](const auto& item)
		                 { return item.kind == ManagedExtensionKind::Inspector && item.target == targetIdentity; });
		if (descriptor == managedExtensions.end())
		{
			return Result<std::shared_ptr<AssetPreviewExtension>>::Success({});
		}
		auto openedResources = ResourceSession::Open(workspace->ContentFiles(), workspace->AssetResolver());
		if (!openedResources)
		{
			return Result<std::shared_ptr<AssetPreviewExtension>>::Failure(openedResources.error);
		}
		auto resources = std::shared_ptr<ResourceSession>(std::move(openedResources.value));
		ManagedEditorContext previewContext;
		previewContext.workspace = workspace.get();
		previewContext.registry = project ? &project->components : nullptr;
		previewContext.targetUsesDocument = false;
		previewContext.canEditTarget = false;
		previewContext.assetSelection = target.identity;
		previewContext.targetIdentity = targetIdentity;
		switch (target.kind)
		{
			case AssetPreviewKind::Material:
			{
				auto loaded = resources->LoadMaterial(target.identity.guid, target.identity.localFileId);
				if (!loaded)
				{
					return Result<std::shared_ptr<AssetPreviewExtension>>::Failure(loaded.error);
				}
				previewContext.targetMaterial = std::move(loaded.value);
				break;
			}
			case AssetPreviewKind::Texture:
			{
				auto loaded = resources->LoadTexture(target.identity.guid, target.identity.localFileId);
				if (!loaded)
				{
					return Result<std::shared_ptr<AssetPreviewExtension>>::Failure(loaded.error);
				}
				previewContext.targetTexture = std::move(loaded.value);
				break;
			}
			case AssetPreviewKind::Mesh:
			{
				auto loaded = resources->LoadMesh(target.identity.guid, target.identity.localFileId);
				if (!loaded)
				{
					return Result<std::shared_ptr<AssetPreviewExtension>>::Failure(loaded.error);
				}
				previewContext.targetMesh = std::move(loaded.value);
				break;
			}
			default:
				break;
		}
		if (target.custom && !target.customTypeId.empty())
		{
			nlohmann::json payload{{"Fields", nlohmann::json::object()}, {"FieldTypes", nlohmann::json::object()}};
			if (PathFromUrsaString(target.path.relative).extension() == ".ursaasset")
			{
				auto asset =
				    LoadScriptableAssetSource(workspace->Index().Filesystem(), target.path, target.identity.guid);
				if (!asset)
				{
					return Result<std::shared_ptr<AssetPreviewExtension>>::Failure(asset.error);
				}
				previewContext.assetSelection = AssetReference{asset.value.SourceGuid(), asset.value.LocalFileId()};
				previewContext.targetIdentity = "asset:" + asset.value.TypeId();
				payload = asset.value.Payload();
			}
			else
			{
				auto graph = LoadScriptableAssetGraph(*resources, target.identity);
				if (!graph)
				{
					return Result<std::shared_ptr<AssetPreviewExtension>>::Failure(graph.error);
				}
				const auto found = std::find_if(graph.value.assets.begin(), graph.value.assets.end(),
				                                [&](const auto& item)
				                                {
					                                return item.SourceGuid() == graph.value.root.guid &&
					                                       item.LocalFileId() == graph.value.root.localFileId;
				                                });
				if (found == graph.value.assets.end())
				{
					return Result<std::shared_ptr<AssetPreviewExtension>>::Failure(
					    "The custom Preview root asset is missing from its graph");
				}
				previewContext.assetSelection = graph.value.root;
				previewContext.targetIdentity = "asset:" + found->TypeId();
				payload = found->Payload();
			}
			SerializedTargetAdapter adapter;
			adapter.resources = resources.get();
			adapter.capture = [payload] { return Result<nlohmann::json>::Success(payload); };
			previewContext.serializedTarget = std::move(adapter);
		}
		const String extensionId = descriptor->id;
		const std::weak_ptr<Scripting::DotNetHost> weakHost = managedHost;
		const UInt64 scriptSession = editingScriptSession;
		auto extension = std::make_shared<AssetPreviewExtension>(
		    extensionId,
		    [weakHost, scriptSession, extensionId, resources](UInt64 instance, Scripting::ManagedPreviewPhase phase,
		                                                      const ViewportRect& rect, ManagedEditorContext& source)
		    {
			    const auto host = weakHost.lock();
			    return host ? InvokeManagedEditorPreview(*host, scriptSession, extensionId, instance, phase, rect,
			                                             source)
			                : Result<Scripting::ManagedPreviewResult>::Failure("Preview script environment is closed");
		    });
		extension->Bind(previewContext);
		auto query = extension->Invoke(Scripting::ManagedPreviewPhase::Query);
		if (!query)
		{
			return Result<std::shared_ptr<AssetPreviewExtension>>::Failure(query.error);
		}
		if (!query.value.hasPreview)
		{
			return Result<std::shared_ptr<AssetPreviewExtension>>::Success({});
		}
		return Result<std::shared_ptr<AssetPreviewExtension>>::Success(std::move(extension));
	};
}

bool EditorApplication::BeforeImporterSelection(const EditorSelectionContext& next)
{
	if (HasActiveReferencePickerSession(gui ? gui->Context() : nullptr))
	{
		pendingPickerSelection = next;
		RequestCancelReferencePickerSessions(gui ? gui->Context() : nullptr);
		return false;
	}
	const bool sourceModified = assetInspectorPanel.HasModifiedSource();
	const auto dirtyPath = sourceModified ? assetInspectorPanel.ModifiedSourcePath()
	                       : assetImporterInspector && assetImporterInspector->HasModified()
	                           ? assetImporterInspector->SourcePath()
	                           : VirtualPath{};
	const auto* current = selectionContext.PrimaryEntry();
	const auto* nextPrimary = next.PrimaryEntry();
	const bool keepsDirtyTarget = sourceModified
	                                  ? assetInspectorPanel.RetainsModifiedTargets(next)
	                                  : current && nextPrimary && current->kind == EditorSelectionKind::Asset &&
	                                        nextPrimary->SameIdentity(*current) && nextPrimary->assetPath == dirtyPath;
	if (dirtyPath.scheme.empty() || keepsDirtyTarget)
	{
		return true;
	}
	if (!pendingImporterSelection)
	{
		importerSelectionPopup = true;
	}
	pendingImporterSelection = next;
	pendingSourceAsset = assetInspectorPanel.HasModifiedSource();
	return false;
}

void EditorApplication::DrawImporterSelectionPrompt()
{
	if (importerSelectionPopup)
	{
		ImGui::OpenPopup(pendingSourceAsset ? "Unsaved Asset" : "Unapplied Import Settings");
		importerSelectionPopup = false;
	}
	if (!pendingImporterSelection)
	{
		return;
	}
	const auto request = [this](const VirtualPath& path) { RequestAssetImport(path, true); };
	const bool canSave = !play.Active() && !AssetWorkPending() && !ScriptWorkPending();
	const auto resolution = pendingSourceAsset ? assetInspectorPanel.DrawSourceSelectionPrompt(request, canSave)
	                                           : assetImporterInspector->DrawSelectionPrompt(request, canSave);
	if (resolution == ImporterSelectionResult::Cancelled)
	{
		pendingImporterSelection.reset();
		pendingSourceAsset = false;
		pendingImporterOpen = {};
		exitAfterInspectorPrompt = false;
	}
	const bool accept = resolution == ImporterSelectionResult::Accepted;
	if (accept && pendingImporterSelection)
	{
		const auto next = std::move(*pendingImporterSelection);
		pendingImporterSelection.reset();
		pendingSourceAsset = false;
		assetImporterInspector.reset();
		if (!selectionContext.SelectEntries(next.entries, next.primaryIndex, next.rangeAnchor))
		{
			workspaceError = "The pending selection is no longer valid after resolving the asset draft.";
			return;
		}
		if (next.kind == EditorSelectionKind::Asset)
		{
			projectBrowser.SelectAsset(next.assetPath);
			hierarchy.ClearSelection();
		}
		else if (next.kind == EditorSelectionKind::GameObject)
		{
			if (documents && documents->Current() && documents->Current()->Id() == next.documentId)
			{
				if (const auto draft = documents->Current()->Payload<SceneDraft>())
				{
					if (draft->Kind() == ResourceKind::Prefab && draft->GetPrefabAsset())
					{
						Vector<GameObject::Ptr> pending{draft->GetPrefabAsset()->Root()};
						while (!pending.empty())
						{
							auto object = std::move(pending.back());
							pending.pop_back();
							if (object->Id() == next.objectId)
							{
								hierarchy.Select(*draft->GetPrefabAsset(), object);
								break;
							}
							for (const auto& child : object->Children())
							{
								pending.push_back(child);
							}
						}
					}
					else if (const auto object = draft->GetScene().GameObjectById(next.objectId))
					{
						hierarchy.Select(draft->GetScene(), object.value);
					}
				}
			}
		}
		else
		{
			hierarchy.ClearSelection();
		}
		if (!pendingImporterOpen.scheme.empty())
		{
			pendingManagedAsset = std::move(pendingImporterOpen);
			pendingImporterOpen = {};
		}
		if (exitAfterInspectorPrompt)
		{
			exitAfterInspectorPrompt = false;
			exitRequested = true;
			const auto closing = documents->RequestClose();
			if (!closing)
			{
				workspaceError = closing.error;
			}
		}
	}
}

Result<bool> EditorApplication::InvokeEditorTool(const ManagedExtensionDescriptor& descriptor)
{
	if (!managedHost || !editingScriptSession)
	{
		return Result<bool>::Failure("No editing script session is available");
	}
	ManagedEditorContext context;
	context.document = documents ? documents->Current() : nullptr;
	context.documents = documents.get();
	context.workspace = workspace.get();
	context.registry = &project->components;
	ConfigureReferencePreviewFactory(context);
	if (selectionContext.kind == EditorSelectionKind::Asset)
	{
		const auto* asset = projectBrowser.Find(selectionContext.assetPath);
		if (asset && !asset->folder)
		{
			context.assetSelection = AssetReference{asset->guid, 0};
			context.assetSelectionName = asset->name;
		}
	}
	context.openAsset = [this](const VirtualPath& path)
	{
		pendingManagedAsset = path;
		return Result<void>{};
	};
	if (context.document)
	{
		auto draft = context.document->Payload<SceneDraft>();
		if (draft)
		{
			if (draft->Kind() == ResourceKind::Prefab && draft->GetPrefabAsset())
			{
				context.selection.prefab = draft->GetPrefabAsset();
				context.selection.roots = {draft->GetPrefabAsset()->Root()};
				auto selected = hierarchy.SelectedGameObject(*draft->GetPrefabAsset());
				if (selected)
				{
					context.selection.object = selected.value;
				}
			}
			else
			{
				context.selection.scene = &draft->GetScene();
				context.selection.roots = draft->GetScene().RootGameObjects();
				auto selected = hierarchy.SelectedGameObject(draft->GetScene());
				if (selected)
				{
					context.selection.object = selected.value;
				}
			}
		}
	}
	return InvokeManagedEditorExtension(*managedHost, editingScriptSession, descriptor.id, context);
}

void EditorApplication::DrawManagedMenus(const String& root)
{
	Set<String> submenus;
	const String prefix = root + "/";
	for (const auto& extension : managedExtensions)
	{
		if ((extension.kind != ManagedExtensionKind::Menu && extension.kind != ManagedExtensionKind::Window) ||
		    extension.path.rfind(prefix, 0) != 0)
		{
			continue;
		}
		const String remainder = extension.path.substr(prefix.size());
		const Size separator = remainder.find('/');
		if (separator != String::npos)
		{
			submenus.insert(remainder.substr(0, separator));
			continue;
		}
		if (Icons::MenuItem(remainder.c_str()))
		{
			if (extension.kind == ManagedExtensionKind::Window)
			{
				managedOpenWindows.insert(extension.id);
			}
			else
			{
				auto executed = InvokeEditorTool(extension);
				if (!executed)
				{
					inspectorError = executed.error;
				}
			}
		}
	}
	for (const String& submenu : submenus)
	{
		if (Icons::BeginMenu(submenu.c_str()))
		{
			DrawManagedMenus(prefix + submenu);
			ImGui::EndMenu();
		}
	}
}

Result<void> EditorApplication::RenderManagedViewport(Scene& renderScene,
                                                      const std::shared_ptr<Rendering::RenderTextureResource>& target,
                                                      std::optional<Rendering::CameraType> cameraFilter,
                                                      std::optional<Rendering::CameraData> cameraOverride,
                                                      Vector<ResourceId> excludedObjects)
{
	if (!target || !target->description.width || !target->description.height)
	{
		return Result<void>::Failure("Managed viewport needs a valid output target");
	}
	std::shared_ptr<Scripting::DotNetHost> host;
	Scripting::ManagedSceneApi* stableApi = nullptr;
	UInt64 session = 0;
	if (play.Active())
	{
		auto services = std::static_pointer_cast<ManagedPlaySessionState>(play.ServiceOwner());
		if (!services || !services->host || !services->sceneApi || !play.Resources())
		{
			return Result<void>::Failure("Run render services are unavailable");
		}
		host = services->host;
		stableApi = services->sceneApi.get();
		session = services->sessionId;
	}
	else
	{
		if (!managedHost || !editingScriptSession || !editingScriptServices)
		{
			return Result<void>::Failure("Editing render services are unavailable");
		}
		auto services = editingScriptServices;
		if (!services || !services->sceneApi || !services->resources)
		{
			return Result<void>::Failure("Editing render resources are unavailable");
		}
		host = managedHost;
		stableApi = services->sceneApi.get();
		session = editingScriptSession;
	}
	auto bound = host->BindScriptSession(session, *stableApi);
	if (!bound)
	{
		return bound;
	}
	stableApi->SetRenderSceneOverride(&renderScene);
	stableApi->SetRenderOutput(target);
	stableApi->SetRenderCameraSelection(cameraFilter, std::move(cameraOverride));
	stableApi->SetRenderObjectExclusions(std::move(excludedObjects));
	if (play.Active() && cameraFilter == Rendering::CameraType::Game && !cameraOverride)
	{
		auto services = std::static_pointer_cast<ManagedPlaySessionState>(play.ServiceOwner());
		if (services && services->guiCanvas)
		{
			stableApi->SetGameGuiOutput(++services->guiSequence, services->guiCanvas);
		}
	}
	auto rendered =
	    host->RenderScene(session, Float32(target->description.width) / Float32(target->description.height));
	stableApi->SetRenderObjectExclusions({});
	stableApi->SetRenderSceneOverride(nullptr);
	stableApi->SetRenderCameraSelection({});
	stableApi->SetRenderOutput(nullptr);
	return rendered;
}

void EditorApplication::DrawPlayToolbar(const EditorDocument* current)
{
	const auto* selectedDocument = current;
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(viewport->WorkPos, ImGuiCond_Always);
	ImGui::SetNextWindowSize(ImVec2(viewport->WorkSize.x, EditorToolbarHeight()), ImGuiCond_Always);
	constexpr ImGuiWindowFlags toolbarFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
	                                          ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
	                                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
	ImGui::Begin("##EditorToolbar", nullptr, toolbarFlags);
	const auto& style = ImGui::GetStyle();
	const Float32 available = ImGui::GetContentRegionAvail().x;
	const Float32 gap = style.ItemSpacing.x;
	const Float32 button = std::clamp((available - 3.f * gap) / 4.f, 1.f, Icons::ToolbarButtonSize());
	const Float32 groupWidth = button * 3.f + gap * 2.f;
	const Float32 left = ImGui::GetCursorPosX();
	const Float32 statusX = left + available - button;
	const Float32 start = left + std::max(0.f, (available - groupWidth) * .5f);
	const Float32 groupX =
	    scriptBuildStatus.empty() ? start : std::max(left, std::min(start, statusX - gap - groupWidth));
	if (selectedDocument && groupX - left >= ImGui::GetFontSize() * 4.f)
	{
		const auto name = selectedDocument->Path().FileName() + (selectedDocument->Dirty() ? " *" : "");
		const Float32 extent = ImGui::GetFontSize();
		const Float32 height = Icons::ToolbarButtonSize();
		const auto origin = ImGui::GetCursorScreenPos();
		Icons::Draw(Icons::ForAsset(false, selectedDocument->Kind(), {}, name),
		            {origin.x, origin.y + (height - extent) * .5f}, extent,
		            ImGui::GetStyleColorVec4(ImGuiCol_TabSelectedOverline));
		const Float32 right = origin.x + groupX - left - gap;
		ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(),
		                          {origin.x + extent + gap, origin.y + (height - extent) * .5f},
		                          {right, origin.y + height}, right, name.c_str(), nullptr, nullptr);
	}
	ImGui::SetCursorPosX(groupX);
	const bool canRun = selectedDocument && selectedDocument->Kind() == ResourceKind::Scene &&
	                    !documents->PromptPending() && !scriptIdeJob.valid() && !ideGenerationRequested;
	if (!play.Active() && (requestRun || runAfterScriptBuild) &&
	    (!canRun || (pendingRunDocument && selectedDocument->Id() != pendingRunDocument)))
	{
		requestRun = false;
		runAfterScriptBuild = false;
		pendingRunDocument = {};
	}
	const bool awaitingPlay = !play.Active() && (requestRun || runAfterScriptBuild);
	const bool playingOrRequested = play.Active() || awaitingPlay;
	const ImGuiIO& playInput = ImGui::GetIO();
	const bool playShortcutInputAllowed = !playInput.WantTextInput && !ImGui::IsAnyItemActive();
	const bool shortcutCtrl = playInput.KeyCtrl || playInput.KeySuper;
	const bool playToggleShortcut = playShortcutInputAllowed && shortcutCtrl && !playInput.KeyShift &&
	                                !playInput.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_P, false) &&
	                                (play.Active() || canRun || awaitingPlay);
	ImGui::BeginDisabled(!play.Active() && !canRun);
	const bool runClicked = Icons::ToolbarButton("Run", playingOrRequested ? Icons::Icon::Stop : Icons::Icon::Play,
	                                             play.Active()  ? "Stop"
	                                             : awaitingPlay ? "Cancel Play"
	                                                            : "Play",
	                                             playingOrRequested, button, nullptr, playingOrRequested ? "■" : "▶") ||
	                        playToggleShortcut;
	const bool runAction = runClicked || requestRun;
	if (runClicked && awaitingPlay)
	{
		requestRun = false;
		runAfterScriptBuild = false;
		pendingRunDocument = {};
	}
	else if (runAction && HasActiveReferencePickerSession(gui ? gui->Context() : nullptr))
	{
		requestRun = false;
		RequestCancelReferencePickerSessions(gui ? gui->Context() : nullptr, [this] { requestRun = true; });
	}
	else if (runAction && !play.Active() && scriptBuildJob.valid())
	{
		requestRun = false;
		runAfterScriptBuild = true;
		pendingRunDocument = selectedDocument->Id();
	}
	else if (runAction && !play.Active() && scriptCheckJob.valid())
	{
		// Keep the periodic source scan from dimming Play, but serialize a requested start behind it.
		requestRun = true;
		if (!pendingRunDocument)
		{
			pendingRunDocument = selectedDocument->Id();
		}
	}
	else if (runAction)
	{
		requestRun = false;
		pendingRunDocument = {};
		runAfterScriptBuild = false;
		if (play.Active())
		{
			play.Stop();
			if (documents && documents->Current())
			{
				auto draft = documents->Current()->Payload<SceneDraft>();
				auto selected = draft && editSelectionBeforePlay
				                    ? draft->GetScene().GameObjectById(editSelectionBeforePlay)
				                    : Result<GameObject::Ptr>::Failure("No pre-play selection");
				if (selected)
				{
					auto restored = hierarchy.Select(draft->GetScene(), selected.value);
					if (!restored)
					{
						inspectorError = restored.error;
					}
				}
				else
				{
					hierarchy.ClearSelection();
				}
			}
			editSelectionBeforePlay = {};
			selectionContext = selectionBeforePlay;
			selectionBeforePlay = {};
			documents->SetSaveBlocked(false);
			viewportFocused = false;
			focusedGameViewport = nullptr;
		}
		else
		{
			bool scriptsReady = true;
			PlayContextSetup playSetup = project->playContextSetup;
			if (scriptBuildService)
			{
				auto selectedDocumentBuild = scriptBuildService->IsBuildCurrent(ScriptAssemblyGroup::Game);
				scriptsReady = selectedDocumentBuild && selectedDocumentBuild.value;
				if (!selectedDocumentBuild)
				{
					scriptBuildStatus = selectedDocumentBuild.error;
				}
				else if (!selectedDocumentBuild.value)
				{
					ScriptBuildService* service = scriptBuildService.get();
					consolePanel.NotifyBuildStarted();
					scriptBuildJob = std::async(std::launch::async,
					                            [service] { return service->Build(ScriptAssemblyGroup::Editor); });
					runAfterScriptBuild = true;
					pendingRunDocument = selectedDocument->Id();
					scriptBuildStatus = "正在编译最新脚本，成功后进入 Run……";
				}
				if (scriptsReady && scriptBuildService)
				{
					Vector<ScriptSourceAsset> sources = scriptBuildService->Database().ScriptSources();
					const bool hasScriptComponent =
					    selectedDocument && selectedDocument->Kind() == ResourceKind::Scene &&
					    selectedDocument->Payload<SceneDraft>() &&
					    HasManagedScriptComponent(selectedDocument->Payload<SceneDraft>()->GetScene());
					if (sources.empty() && hasScriptComponent)
					{
						scriptsReady = false;
						scriptBuildStatus = "当前场景包含脚本组件，但项目没有可用的 C# 脚本源码。";
					}
					else if (!sources.empty())
					{
						const VirtualPath gameAssemblyPath =
						    VirtualPath::Parse(String(editorLibraryScheme) + ":ScriptBuild/Manifests/Game.json").value;
						auto assemblyBytes = scriptBuildService->Database().Filesystem().Read(gameAssemblyPath);
						if (!assemblyBytes)
						{
							scriptsReady = false;
							scriptBuildStatus = "无法读取当前游戏脚本程序集：" + assemblyBytes.error;
						}
						else
						{
							auto readyHost = EnsureManagedHost();
							if (!readyHost)
							{
								scriptsReady = false;
								scriptBuildStatus = readyHost.error;
							}
							if (scriptsReady && managedHost)
							{
								auto userPlaySetup = project->playContextSetup;
								auto managed = managedHost;
								VirtualPath gameContent = gameAssemblyPath;
								playSetup = [this, userPlaySetup, managed, gameContent](
								                ComponentLoadContext& context) -> Result<std::shared_ptr<void>>
								{
									std::shared_ptr<void> projectServices;
									if (userPlaySetup)
									{
										auto setup = userPlaySetup(context);
										if (!setup)
										{
											return Result<std::shared_ptr<void>>::Failure(setup.error);
										}
										projectServices = std::move(setup.value);
									}
									auto session = std::make_shared<ManagedPlaySessionState>();
									session->host = managed;
									session->projectServices = std::move(projectServices);
									auto domain = managed->CreateScriptSession(false);
									if (!domain)
									{
										return Result<std::shared_ptr<void>>::Failure(domain.error);
									}
									session->sessionId = domain.value;
									auto loaded = managed->LoadScriptContent(domain.value, gameContent);
									if (!loaded)
									{
										return Result<std::shared_ptr<void>>::Failure(loaded.error);
									}
									auto validated = managed->ValidateScriptSession(domain.value);
									if (!validated)
									{
										return Result<std::shared_ptr<void>>::Failure(validated.error);
									}
									auto graphicsSettings =
									    Rendering::ReadGraphicsSettings(workspace->Index().Filesystem());
									if (!graphicsSettings)
									{
										return Result<std::shared_ptr<void>>::Failure(graphicsSettings.error);
									}
									if (graphicsSettings.value.renderPipeline.guid)
									{
										if (!scriptBuildService)
										{
											return Result<std::shared_ptr<void>>::Failure(
											    "Project Graphics selects a pipeline but the C# type catalog is "
											    "unavailable");
										}
										auto validPipeline = Rendering::ValidatePipelineAsset(
										    workspace->Index().Filesystem(), workspace->AssetResolver(),
										    scriptBuildService->ScriptTypes(), graphicsSettings.value.renderPipeline);
										if (!validPipeline)
										{
											return Result<std::shared_ptr<void>>::Failure(validPipeline.error);
										}
									}
									context.SetSceneReadyCallback(
									    [this, session, pipeline = graphicsSettings.value.renderPipeline](
									        Scene& scene, ComponentLoadContext& loadContext) -> Result<void>
									    {
										    // Accept game title requests during Play while retaining the editor document title.
										    session->sceneApi = std::make_unique<Scripting::ManagedSceneApi>(
										        scene, &loadContext.Resources(), [](const String&) {});
										    session->sceneApi->SetRenderDevice(device);
										    auto bound = session->host->BindScriptSession(session->sessionId,
										                                                  *session->sceneApi);
										    if (!bound)
										    {
											    return bound;
										    }
										    auto configured =
										        session->host->ConfigureRenderPipeline(session->sessionId, pipeline);
										    if (!configured)
										    {
											    return Result<void>::Failure(
											        "Project Graphics pipeline could not be configured for Run: " +
											        configured.error);
										    }
										    session->scriptRuntime = std::make_unique<Scripting::ManagedScriptRuntime>(
										        scene, *session->host, *session->sceneApi, session->sessionId);
										    return session->scriptRuntime->AttachSerializedComponents();
									    });
									return Result<std::shared_ptr<void>>::Success(session);
								};
							}
						}
					}
				}
			}
			auto draft = scriptsReady ? selectedDocument->Payload<SceneDraft>() : nullptr;
			if (draft)
			{
				editSelectionBeforePlay = hierarchy.SelectedId();
				selectionBeforePlay = selectionContext;
				auto started =
				    play.Start(*draft, selectedDocument->Id(), project->components, documents->Session(), playSetup);
				inspectorError = started ? String{} : started.error;
				if (started)
				{
					auto runtimeSelection = selectionContext.entries;
					for (auto& entry : runtimeSelection)
					{
						if (entry.kind == EditorSelectionKind::GameObject && entry.documentId == selectedDocument->Id())
						{
							entry.playSession = true;
						}
					}
					selectionContext.ReconcileEntries(std::move(runtimeSelection));
					documents->SetSaveBlocked(true);
				}
				else
				{
					editSelectionBeforePlay = {};
					selectionBeforePlay = {};
				}
			}
		}
	}
	ImGui::EndDisabled();
	ImGui::BeginDisabled(!play.Active());
	{
		ImGui::SameLine();
		const bool pauseShortcut = playShortcutInputAllowed && shortcutCtrl && playInput.KeyShift &&
		                           !playInput.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_P, false) && play.Active();
		if (Icons::ToolbarButton("Pause", Icons::Icon::Pause, play.Paused() ? "Resume" : "Pause", play.Paused(), button,
		                         nullptr, "Ⅱ") ||
		    pauseShortcut)
		{
			if (play.Paused())
			{
				play.Resume();
			}
			else
			{
				play.Pause();
			}
		}
		ImGui::SameLine();
		ImGui::BeginDisabled(!play.Paused());
		const bool stepShortcut = playShortcutInputAllowed && shortcutCtrl && !playInput.KeyShift && playInput.KeyAlt &&
		                          ImGui::IsKeyPressed(ImGuiKey_P, false) && play.Paused();
		if (Icons::ToolbarButton("Step", Icons::Icon::Step, "Step", false, button, nullptr, "›") || stepShortcut)
		{
			play.Step();
		}
		ImGui::EndDisabled();
	}
	ImGui::EndDisabled();
	if (!scriptBuildStatus.empty())
	{
		const bool compiling = scriptBuildJob.valid();
		const Float32 labelWidth = ImGui::CalcTextSize("Compiling scripts").x;
		if (compiling && statusX - labelWidth - gap > groupX + groupWidth + gap)
		{
			ImGui::SameLine(statusX - labelWidth - gap);
			ImGui::AlignTextToFramePadding();
			ImGui::TextDisabled("Compiling scripts");
		}
		ImGui::SameLine(statusX);
		const bool buildFailed =
		    !scriptDiagnostics.empty() &&
		    std::any_of(scriptDiagnostics.begin(), scriptDiagnostics.end(), [](const ScriptDiagnostic& diagnostic)
		                { return diagnostic.severity == "error" || diagnostic.severity == "Error"; });
		if (Icons::ToolbarButton("ScriptBuildStatus",
		                         compiling     ? Icons::Icon::Build
		                         : buildFailed ? Icons::Icon::Error
		                                       : Icons::Icon::Info,
		                         "Script build diagnostics", false, button, nullptr, "…"))
		{
			ImGui::OpenPopup("Script Build Diagnostics");
		}
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		{
			ImGui::SetTooltip("%s", scriptBuildStatus.c_str());
		}
		ImGui::SetNextWindowSize({std::min(700.f, viewport->WorkSize.x), std::min(360.f, viewport->WorkSize.y)},
		                         ImGuiCond_Appearing);
		if (ImGui::BeginPopup("Script Build Diagnostics"))
		{
			for (Size index = 0; index < scriptDiagnostics.size(); ++index)
			{
				const auto& diagnostic = scriptDiagnostics[index];
				ImGui::PushID(static_cast<Int32>(index));
				const String label = diagnostic.severity + " " + diagnostic.code + " " + diagnostic.source.ToString() +
				                     ":" + ToUrsaString(std::to_string(diagnostic.line)) + ":" +
				                     ToUrsaString(std::to_string(diagnostic.column));
				if (!diagnostic.source.scheme.empty() && diagnostic.line && diagnostic.column)
				{
					if (ImGui::Selectable(label.c_str()))
					{
						auto opened = OpenScriptDiagnostic(index);
						if (!opened)
						{
							scriptIdeStatus = opened.error;
							showExternalTools = true;
						}
					}
				}
				else
				{
					ImGui::TextUnformatted(label.c_str());
				}
				ImGui::TextWrapped("%s", diagnostic.message.c_str());
				ImGui::PopID();
			}
			if (scriptDiagnostics.empty() || ImGui::CollapsingHeader("Build status and tool output"))
			{
				ImGui::TextUnformatted(scriptBuildStatus.c_str());
			}
			ImGui::EndPopup();
		}
	}
	ImGui::End();
}

Result<void> EditorApplication::OnGui()
{
	RequestCancelReferencePickerForExternalClick(gui ? gui->Context() : nullptr);
	if (assetPreview)
	{
		auto begun = assetPreview->BeginFrame();
		if (!begun)
		{
			return begun;
		}
	}
	PumpScriptIde();
	if (closeDocumentAfterPickerCancellation)
	{
		closeDocumentAfterPickerCancellation = false;
		if (documents)
		{
			auto closed = documents->RequestClose();
			workspaceError = closed ? String{} : closed.error;
		}
	}
	selectionContext.SetActiveDocument(documents && documents->Current() ? documents->Current()->Id() : ResourceId{});
	hierarchy.SetContextMenuDrawer(
	    [this](UInt32 capabilities) -> Result<UInt32>
	    {
		    if (!managedHost || !editingScriptSession || managedHost->IsSessionFaulted())
		    {
			    return Result<UInt32>::Failure("Managed Editor environment is unavailable");
		    }
		    ManagedEditorContext context;
		    context.document = documents ? documents->Current() : nullptr;
		    context.documents = documents.get();
		    context.workspace = workspace.get();
		    context.hierarchyMenuState = capabilities;
		    auto invoked =
		        InvokeManagedEditorExtension(*managedHost, editingScriptSession, "hierarchy-context-menu", context);
		    if (!invoked)
		    {
			    return Result<UInt32>::Failure(invoked.error);
		    }
		    if (!invoked.value)
		    {
			    return Result<UInt32>::Failure("Managed Hierarchy context menu is unavailable");
		    }
		    return Result<UInt32>::Success(context.hierarchyMenuCommand);
	    });
	hierarchy.SetInputAction(
	    [this](UInt32 capabilities) -> Result<UInt32>
	    {
		    if (!managedHost || !editingScriptSession || managedHost->IsSessionFaulted())
		    {
			    return Result<UInt32>::Failure("Managed Editor environment is unavailable");
		    }
		    ManagedEditorContext context;
		    context.document = documents ? documents->Current() : nullptr;
		    context.documents = documents.get();
		    context.workspace = workspace.get();
		    context.editorInputState = capabilities;
		    auto invoked = InvokeManagedEditorExtension(*managedHost, editingScriptSession, "editor-input", context);
		    if (!invoked)
		    {
			    return Result<UInt32>::Failure(invoked.error);
		    }
		    if (!invoked.value)
		    {
			    return Result<UInt32>::Failure("Managed Editor input handler is unavailable");
		    }
		    return Result<UInt32>::Success(context.editorInputCommand);
	    });
	if (!pendingManagedAsset.scheme.empty())
	{
		const VirtualPath path = std::move(pendingManagedAsset);
		pendingManagedAsset = {};
		auto opened = OpenEditorAsset(path);
		if (!opened)
		{
			workspaceError = opened.error;
		}
	}
	PumpScriptBuild();
	const auto drawDockspace = [this]
	{
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const Float32 toolbarHeight = EditorToolbarHeight();
		const ImVec2 dockspacePosition(viewport->WorkPos.x, viewport->WorkPos.y + toolbarHeight);
		const ImVec2 dockspaceSize(viewport->WorkSize.x, std::max(1.0f, viewport->WorkSize.y - toolbarHeight));
		ImGui::SetNextWindowPos(dockspacePosition, ImGuiCond_Always);
		ImGui::SetNextWindowSize(dockspaceSize, ImGuiCond_Always);
		constexpr ImGuiWindowFlags dockspaceHostFlags =
		    ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
		    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
		    ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
		ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_DockingEmptyBg));
		ImGui::Begin("##UrsaEditorDockspaceHost", nullptr, dockspaceHostFlags);
		ImGui::PopStyleColor();
		ImGui::PopStyleVar(2);
		const ImGuiID dockspace = ImGui::GetID("UrsaEditorDockspace");
		if (!dockLayoutInitialized)
		{
			ImGui::DockBuilderRemoveNode(dockspace);
			ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
			ImGui::DockBuilderSetNodeSize(dockspace, dockspaceSize);
			ImGuiID inspectorDock, workspaceDock, browserDock, hierarchyDock, sceneDock;
			const float inspectorWidth = std::clamp(dockspaceSize.x * 0.24f, 290.f, 460.f);
			const float browserHeight = std::clamp(dockspaceSize.y * 0.31f, 210.f, 360.f);
			ImGui::DockBuilderSplitNode(dockspace, ImGuiDir_Right, std::min(0.32f, inspectorWidth / dockspaceSize.x),
			                            &inspectorDock, &workspaceDock);
			ImGui::DockBuilderSplitNode(workspaceDock, ImGuiDir_Down, std::min(0.38f, browserHeight / dockspaceSize.y),
			                            &browserDock, &workspaceDock);
			ImGui::DockBuilderSplitNode(
			    workspaceDock, ImGuiDir_Left,
			    std::clamp(230.f / std::max(1.f, dockspaceSize.x - inspectorWidth), 0.20f, 0.27f), &hierarchyDock,
			    &sceneDock);
			ImGui::DockBuilderDockWindow("Project", browserDock);
			ImGui::DockBuilderDockWindow("Console", browserDock);
			ImGui::DockBuilderDockWindow("Hierarchy", hierarchyDock);
			ImGui::DockBuilderDockWindow("Scene", sceneDock);
			ImGui::DockBuilderDockWindow("Game", sceneDock);
			ImGui::DockBuilderDockWindow("Inspector", inspectorDock);
			ImGui::DockBuilderFinish(dockspace);
			dockLayoutInitialized = true;
		}
		ImGui::DockSpace(dockspace, ImGui::GetContentRegionAvail(), ImGuiDockNodeFlags_NoCloseButton);
		ImGui::End();
	};
	DrawMainMenuBar();
	const bool applyDefaultTabs = !dockLayoutInitialized;
	drawDockspace();
	DrawExternalTools();
	DrawGraphicsSettings();
	DrawTagLayerSettings();
	if (!activeEditorTool.empty())
	{
		const auto* tool = project->tools.Find(activeEditorTool);
		if (!tool)
		{
			activeEditorTool.clear();
		}
		else
		{
			bool open = true;
			const String windowName = tool->displayName + "##" + tool->id;
			if (ImGui::Begin(windowName.c_str(), &open))
			{
				auto context = [&]()
				{
					EditorToolContext result;
					result.document = documents ? documents->Current() : nullptr;
					if (documents)
					{
						result.resources = &documents->Session();
					}
					if (result.document)
					{
						auto draft = result.document->Payload<SceneDraft>();
						if (draft && result.document->Kind() == ResourceKind::Prefab)
						{
							result.prefab = draft->GetPrefabAsset();
							if (result.prefab)
							{
								auto selected = hierarchy.SelectedGameObject(*result.prefab);
								if (selected)
								{
									result.selection.push_back(selected.value);
								}
							}
						}
						else if (draft && result.document->Kind() == ResourceKind::Scene)
						{
							result.scene = &draft->GetScene();
							auto selected = hierarchy.SelectedGameObject(*result.scene);
							if (selected)
							{
								result.selection.push_back(selected.value);
							}
						}
					}
					return result;
				}();
				ImGuiInspectorUI ui;
				auto drawn = project->tools.Draw(activeEditorTool, context, ui);
				if (!drawn)
				{
					inspectorError = drawn.error;
				}
				else if (drawn.value && context.document)
				{
					context.document->MarkDirty();
				}
			}
			ImGui::End();
			if (!open)
			{
				activeEditorTool.clear();
			}
		}
	}
	for (const auto& extension : managedExtensions)
	{
		if (extension.kind != ManagedExtensionKind::Window || !managedOpenWindows.count(extension.id))
		{
			continue;
		}
		bool open = true;
		const String title = extension.title + "###" + extension.id;
		if (ImGui::Begin(title.c_str(), &open))
		{
			auto drawn = InvokeEditorTool(extension);
			if (!drawn)
			{
				ImGui::TextWrapped("%s", drawn.error.c_str());
			}
		}
		ImGui::End();
		if (!open)
		{
			managedOpenWindows.erase(extension.id);
		}
	}
	DrawProjectBrowser();
	if (shaderImportView && workspace)
	{
		ImGui::Begin("Shader Import");
		ImGui::TextUnformatted(shaderImportView->SourcePath().ToString().c_str());
		ImGui::TextDisabled("%s", shaderImportView->SourceReadOnly() ? "Read-only source" : "Writable project source");
		ImGui::BeginDisabled(play.Active());
		if (Icons::Button("Reimport Shader"))
		{
			RequestAssetImport(shaderImportView->SourcePath(), true);
		}
		ImGui::EndDisabled();
		if (shaderImportView->Imported())
		{
			Icons::SameLine();
			ImGui::TextColored(ImVec4(0.35f, 0.85f, 0.4f, 1.0f), "%s",
			                   shaderImportView->SourceReadOnly() ? "Compiled in memory (read-only)" : "Imported");
		}
		for (const String& dependency : shaderImportView->Dependencies())
		{
			ImGui::TextDisabled("Include: %s", dependency.c_str());
		}
		if (!shaderImportView->Diagnostic().empty())
		{
			ImGui::TextWrapped("%s", shaderImportView->Diagnostic().c_str());
		}
		ImGui::BeginChild("ShaderSource", ImVec2(0, 0), ImGuiChildFlags_Borders);
		ImGui::TextUnformatted(shaderImportView->SourceText().c_str());
		ImGui::EndChild();
		ImGui::End();
	}
	if (panels.showInspectorPanel && selectionContext.kind != EditorSelectionKind::Asset && documents &&
	    documents->Current() && documents->Current()->Kind() == ResourceKind::Texture)
	{
		auto inspected = DrawTextureInspector(*documents->Current(), inspectorError);
		if (!inspected)
		{
			workspaceError = inspected.error;
		}
	}
	if (panels.showInspectorPanel && selectionContext.kind != EditorSelectionKind::Asset && documents &&
	    documents->Current() && documents->Current()->Kind() == ResourceKind::Material)
	{
		ImGuiInspectorUI ui;
		auto inspected = DrawMaterialInspector(*documents->Current(), *documents, *workspace, inspectorError,
		                                       &project->materialInspectors, &ui);
		if (!inspected)
		{
			workspaceError = inspected.error;
		}
	}
	if (documents && documents->Current() &&
	    (documents->Current()->Kind() == ResourceKind::Scene || documents->Current()->Kind() == ResourceKind::Prefab))
	{
		if (displayedSceneId != documents->Current()->Id())
		{
			hierarchy.ClearSelection();
			if (selectionContext.kind == EditorSelectionKind::GameObject &&
			    selectionContext.documentId != documents->Current()->Id())
			{
				selectionContext.Clear();
			}
			displayedSceneId = documents->Current()->Id();
		}
		auto draft = documents->Current()->Payload<SceneDraft>();
		if (draft)
		{
			if (play.Active())
			{
				auto hierarchyResult = hierarchy.Draw(
				    *play.GetScene(), &panels.showHierarchyPanel, draft->LinkedScene(), &selectionContext,
				    documents->Current()->Id(), true, documents->Current()->Revision(), {}, {}, {},
				    documents->Current()->Path().FileName(), workspace ? &workspace->Index().Filesystem() : nullptr);
				if (!hierarchyResult)
				{
					inspectorError = hierarchyResult.error;
				}
			}
			else
			{
				struct PendingAssetDrop
				{
					EditorDragSession session;
					ResourceId target;
					HierarchyDropZone zone;
					ResourceId document;
				};

				Vector<PendingAssetDrop> pendingAssetDrops;
				EditorHierarchy::AssetDropAction queueAssetDrop =
				    [&pendingAssetDrops](Scene&, const EditorDragSession& drag, ResourceId target,
				                         HierarchyDropZone zone, ResourceId documentId)
				{
					pendingAssetDrops.push_back({drag, target, zone, documentId});
					return Result<void>{};
				};
				auto inspected = DrawSceneInspector(
				    *documents->Current(), hierarchy, *documents, *workspace, tagLayerSettings, project->components,
				    project->componentEditors, inspectorError,
				    scriptBuildService ? &scriptBuildService->ScriptTypes() : nullptr, &panels.showHierarchyPanel,
				    &panels.showInspectorPanel,
				    selectionContext.kind != EditorSelectionKind::Asset && panels.showInspectorPanel, &selectionContext,
				    std::move(queueAssetDrop),
				    [this](bool layers)
				    {
					    showTagLayerSettings = true;
					    requestedTagLayerSettingsTab = layers ? 1 : 0;
				    },
				    SelectionCommands().CanCopy(), SelectionCommands().CanPasteAsChild(),
				    [this] { return SelectionCommands().Copy(); }, [this] { return SelectionCommands().Cut(); },
				    [this] { return SelectionCommands().Paste(true); },
				    [this](const Vector<GameObject::Ptr>& targets, Size primaryIndex, SerializedObject* properties,
				           SerializedObjectGroup& propertyGroup, Scene* scene, ComponentLoadContext* loadContext,
				           ManagedPropertyGroupCommit commitPropertyGroup) -> Result<bool>
				    {
					    if (managedGameObjectInspectorId.empty() || !managedHost || managedHost->IsSessionFaulted())
					    {
						    return Result<bool>::Success(false);
					    }
					    if (!documents || !documents->Current() || !scene || !properties || !loadContext ||
					        primaryIndex >= targets.size())
					    {
						    return Result<bool>::Failure("Managed Transform Inspector context is incomplete");
					    }
					    ManagedEditorContext context;
					    context.document = documents->Current();
					    context.documents = documents.get();
					    context.workspace = workspace.get();
					    context.registry = &project->components;
					    context.supportsMultipleObjects = true;
					    context.gameObjectTargets = targets;
					    context.gameObjectPrimaryIndex = primaryIndex;
					    context.serializedProperties = properties;
					    context.serializedPropertyGroup = &propertyGroup;
					    context.commitPropertyGroup = std::move(commitPropertyGroup);
					    context.selection.object = targets[primaryIndex];
					    context.selection.roots = scene->RootGameObjects();
					    context.selection.scene = scene;
					    context.selection.selection = &selectionContext;
					    context.selection.documentId = documents->Current()->Id();
					    context.selection.loadContext = loadContext;
					    context.saveContext.scene = scene;
					    ConfigureReferencePreviewFactory(context);
					    return InvokeManagedEditorExtension(*managedHost, editingScriptSession,
					                                        managedGameObjectInspectorId, context);
				    },
				    [this](const Vector<GameObject::Ptr>& targets, Size primaryIndex, SerializedObject* properties,
				           SerializedObjectGroup& propertyGroup, Scene* scene, ComponentLoadContext* loadContext,
				           ManagedPropertyGroupCommit commitPropertyGroup) -> Result<bool>
				    {
					    if (managedGameObjectInspectorId.empty() || !managedHost || managedHost->IsSessionFaulted())
					    {
						    return Result<bool>::Success(false);
					    }
					    if (!documents || !documents->Current() || !scene || !properties || !loadContext ||
					        primaryIndex >= targets.size())
					    {
						    return Result<bool>::Failure("Managed Transform actions context is incomplete");
					    }
					    ManagedEditorContext context;
					    context.document = documents->Current();
					    context.documents = documents.get();
					    context.workspace = workspace.get();
					    context.registry = &project->components;
					    context.supportsMultipleObjects = true;
					    context.gameObjectTargets = targets;
					    context.gameObjectPrimaryIndex = primaryIndex;
					    context.serializedProperties = properties;
					    context.serializedPropertyGroup = &propertyGroup;
					    context.commitPropertyGroup = std::move(commitPropertyGroup);
					    context.selection.object = targets[primaryIndex];
					    context.selection.roots = scene->RootGameObjects();
					    context.selection.scene = scene;
					    context.selection.selection = &selectionContext;
					    context.selection.documentId = documents->Current()->Id();
					    context.selection.loadContext = loadContext;
					    context.saveContext.scene = scene;
					    ConfigureReferencePreviewFactory(context);
					    return InvokeManagedEditorExtension(*managedHost, editingScriptSession,
					                                        "inspector-actions:scene:ursa.GameObject", context);
				    },
				    [this](const Vector<GameObject::Ptr>& targets, Size primaryIndex, SerializedObject* properties,
				           SerializedObjectGroup& propertyGroup, Scene* scene, ComponentLoadContext* loadContext,
				           ManagedPropertyGroupCommit commitPropertyGroup,
				           const ProjectTagLayerSettings& tagLayerSettings,
				           std::function<void(bool)> openTagLayerSettings) -> Result<bool>
				    {
					    if (managedGameObjectInspectorId.empty() || !managedHost || managedHost->IsSessionFaulted())
					    {
						    return Result<bool>::Success(false);
					    }
					    if (!documents || !documents->Current() || !scene || !properties || !loadContext ||
					        primaryIndex >= targets.size())
					    {
						    return Result<bool>::Failure("Managed GameObject header context is incomplete");
					    }
					    ManagedEditorContext context;
					    context.document = documents->Current();
					    context.documents = documents.get();
					    context.workspace = workspace.get();
					    context.registry = &project->components;
					    context.supportsMultipleObjects = true;
					    context.gameObjectTargets = targets;
					    context.gameObjectPrimaryIndex = primaryIndex;
					    context.projectTags = tagLayerSettings.tags;
					    context.projectLayers = tagLayerSettings.layers;
					    context.openTagLayerSettings = std::move(openTagLayerSettings);
					    context.serializedProperties = properties;
					    context.serializedPropertyGroup = &propertyGroup;
					    context.commitPropertyGroup = std::move(commitPropertyGroup);
					    context.selection.object = targets[primaryIndex];
					    context.selection.roots = scene->RootGameObjects();
					    context.selection.scene = scene;
					    context.selection.selection = &selectionContext;
					    context.selection.documentId = documents->Current()->Id();
					    context.selection.loadContext = loadContext;
					    context.saveContext.scene = scene;
					    ConfigureReferencePreviewFactory(context);
					    auto invoked = InvokeManagedEditorExtension(*managedHost, editingScriptSession,
					                                                "inspector-header:scene:ursa.GameObject", context);
					    return invoked ? Result<bool>::Success(true) : Result<bool>::Failure(invoked.error);
				    });
				if (!inspected)
				{
					workspaceError = inspected.error;
				}
				else
				{
					for (const auto& pending : pendingAssetDrops)
					{
						Vector<SceneAssetPlacement> placements;
						String placementError;
						if (!documents->Current() || pending.document != documents->Current()->Id())
						{
							placementError = "The Scene document changed before asset placement";
						}
						Set<String> seen;
						for (const auto& source : pending.session.sources)
						{
							if (!placementError.empty())
							{
								break;
							}
							const auto& identity = source.identity;
							if (identity.kind != EditorSelectionKind::Asset ||
							    identity.assetRole != EditorAssetSelectionRole::Source || identity.assetLocalFileId ||
							    !identity.assetGuid || identity.IsMissing())
							{
								placementError = "Hierarchy accepts only Prefab or Model main assets";
								break;
							}
							if (!seen.insert(identity.assetGuid.ToString()).second)
							{
								continue;
							}
							auto artifact = workspace->Database()->ResolveImportedArtifact(identity.assetGuid);
							if (!artifact || (artifact.value.kind != "Prefab" && artifact.value.kind != "Model"))
							{
								placementError =
								    artifact ? "Hierarchy accepts only Prefab or Model main assets" : artifact.error;
								break;
							}
							SceneAssetPlacement item{identity.assetGuid, artifact.value.kind, nlohmann::json::object()};
							if (item.kind == "Model")
							{
								auto bytes = workspace->Index().Filesystem().Read(artifact.value.path);
								if (!bytes)
								{
									placementError = bytes.error;
									break;
								}
								try
								{
									item.modelDocument =
									    nlohmann::json::from_cbor(bytes.value.begin(), bytes.value.end());
								}
								catch (const std::exception& error)
								{
									placementError = ToUrsaString(error.what());
									break;
								}
								if (item.modelDocument.value("format", std::string{}) != "UrsaModel" ||
								    !item.modelDocument.contains("nodes") || !item.modelDocument["nodes"].is_array())
								{
									placementError = "Imported Model main asset is invalid";
									break;
								}
							}
							placements.push_back(std::move(item));
						}
						if (placementError.empty() && placements.empty())
						{
							placementError = "The drag contains no placeable main assets";
						}
						ResourceId parentId = pending.target;
						Size insertIndex = std::numeric_limits<Size>::max();
						if (placementError.empty() && pending.target && pending.zone != HierarchyDropZone::Into)
						{
							auto target = draft->GetScene().GameObjectById(pending.target);
							if (!target)
							{
								placementError = target.error;
							}
							else
							{
								auto parent = draft->GetScene().ParentOf(target.value);
								if (!parent)
								{
									placementError = parent.error;
								}
								else if (parent.value)
								{
									auto parentPersistentId = draft->GetScene().PersistentId(parent.value);
									if (!parentPersistentId)
									{
										placementError = parentPersistentId.error;
									}
									else
									{
										parentId = parentPersistentId.value;
									}
								}
								else
								{
									parentId = {};
								}
								Vector<GameObject::Ptr> siblings;
								if (parent.value)
								{
									auto children = draft->GetScene().ChildrenOf(parent.value);
									if (!children)
									{
										placementError = children.error;
									}
									else
									{
										siblings = std::move(children.value);
									}
								}
								else
								{
									siblings = draft->GetScene().RootGameObjects();
								}
								auto position = std::find(siblings.begin(), siblings.end(), target.value);
								if (position == siblings.end())
								{
									placementError = "Hierarchy target changed before asset placement";
								}
								else
								{
									insertIndex = static_cast<Size>(std::distance(siblings.begin(), position)) +
									              (pending.zone == HierarchyDropZone::Below ? 1 : 0);
								}
							}
						}
						else if (placementError.empty() && pending.target)
						{
							auto parent = draft->GetScene().GameObjectById(pending.target);
							if (!parent)
							{
								placementError = parent.error;
							}
							else
							{
								auto children = draft->GetScene().ChildrenOf(parent.value);
								if (!children)
								{
									placementError = children.error;
								}
								else
								{
									insertIndex = children.value.size();
								}
							}
						}
						else if (placementError.empty())
						{
							insertIndex = draft->GetScene().RootGameObjects().size();
						}
						Result<Vector<ResourceId>> placed =
						    placementError.empty()
						        ? draft->PlaceImportedAssets(placements, parentId, insertIndex,
						                                     documents->Current()->Path(), documents->Current()->Id())
						        : Result<Vector<ResourceId>>::Failure(placementError);
						if (!placed)
						{
							placementError = placed.error;
						}
						if (!placementError.empty())
						{
							inspectorError = placementError;
						}
					}
				}
			}
			VirtualFileSystem* settingsFiles = workspace ? &workspace->Index().Filesystem() : nullptr;
			const String projectKey = workspace ? ProjectSettingsKey(workspace->ProjectRoot()) : String("default");
			const ResourceId selectionBeforeSceneView = hierarchy.SelectedId();
			const auto placeSceneAssets = [this, draft](const EditorDragSession& drag, Vec3 position) -> Result<void>
			{
				if (!workspace || !documents || !documents->Current() || play.Active() ||
				    draft->Kind() != ResourceKind::Scene)
				{
					return Result<void>::Failure("Drop assets into an open Scene while Play mode is stopped");
				}
				Vector<SceneAssetPlacement> placements;
				Set<String> seen;
				for (const auto& source : drag.sources)
				{
					const auto& identity = source.identity;
					if (identity.kind != EditorSelectionKind::Asset ||
					    identity.assetRole != EditorAssetSelectionRole::Source || identity.assetLocalFileId ||
					    !identity.assetGuid || identity.IsMissing())
					{
						return Result<void>::Failure("Scene placement accepts only Prefab or Model main assets");
					}
					if (!seen.insert(identity.assetGuid.ToString()).second)
					{
						continue;
					}
					auto artifact = workspace->Database()->ResolveImportedArtifact(identity.assetGuid);
					if (!artifact || (artifact.value.kind != "Prefab" && artifact.value.kind != "Model"))
					{
						return Result<void>::Failure(
						    artifact ? "Scene placement accepts only Prefab or Model main assets" : artifact.error);
					}
					SceneAssetPlacement placement{identity.assetGuid, artifact.value.kind, nlohmann::json::object()};
					if (placement.kind == "Model")
					{
						auto bytes = workspace->Index().Filesystem().Read(artifact.value.path);
						if (!bytes)
						{
							return Result<void>::Failure(bytes.error);
						}
						try
						{
							placement.modelDocument = nlohmann::json::from_cbor(bytes.value.begin(), bytes.value.end());
						}
						catch (const std::exception& error)
						{
							return Result<void>::Failure(ToUrsaString(error.what()));
						}
					}
					placements.push_back(std::move(placement));
				}
				const ResourceId parentId = hierarchy.DefaultParent(draft->GetScene(), documents->Current()->Id());
				Size insertionIndex = draft->GetScene().RootGameObjects().size();
				Vec3 localPosition = position;
				if (parentId)
				{
					auto parent = draft->GetScene().GameObjectById(parentId);
					if (!parent)
					{
						return Result<void>::Failure(parent.error);
					}
					auto children = draft->GetScene().ChildrenOf(parent.value);
					auto world = draft->GetScene().WorldTransform(parent.value);
					if (!children || !world)
					{
						return Result<void>::Failure(!children ? children.error : world.error);
					}
					insertionIndex = children.value.size();
					try
					{
						const Mat4 inverse = world.value.InverseAffine();
						localPosition = {inverse.At(0, 0) * position.x + inverse.At(0, 1) * position.y +
						                     inverse.At(0, 2) * position.z + inverse.At(0, 3),
						                 inverse.At(1, 0) * position.x + inverse.At(1, 1) * position.y +
						                     inverse.At(1, 2) * position.z + inverse.At(1, 3),
						                 inverse.At(2, 0) * position.x + inverse.At(2, 1) * position.y +
						                     inverse.At(2, 2) * position.z + inverse.At(2, 3)};
						if (!std::isfinite(localPosition.x) || !std::isfinite(localPosition.y) ||
						    !std::isfinite(localPosition.z))
						{
							return Result<void>::Failure("Default parent has an invalid world transform");
						}
					}
					catch (const std::exception& error)
					{
						return Result<void>::Failure(String("Default parent transform is singular: ") + error.what());
					}
				}
				auto placed = draft->PlaceImportedAssets(placements, parentId, insertionIndex,
				                                         documents->Current()->Path(), documents->Current()->Id());
				if (!placed)
				{
					return Result<void>::Failure(placed.error);
				}
				for (const ResourceId id : placed.value)
				{
					auto object = draft->GetScene().GameObjectById(id);
					if (!object)
					{
						return Result<void>::Failure(object.error);
					}
					auto transform = draft->GetScene().GetLocalTransform(object.value);
					if (!transform)
					{
						return Result<void>::Failure(transform.error);
					}
					transform.value.position = localPosition;
					auto moved = draft->GetScene().SetLocalTransform(object.value, transform.value);
					if (!moved)
					{
						return moved;
					}
				}
				if (!placed.value.empty())
				{
					auto first = draft->GetScene().GameObjectById(placed.value.front());
					if (first)
					{
						auto selected = hierarchy.Select(draft->GetScene(), first.value);
						if (selected)
						{
							selectionContext.SelectGameObject(documents->Current()->Id(), placed.value.front());
						}
					}
				}
				documents->Current()->MarkDirty();
				return {};
			};
			auto drawn =
			    sceneViewPanel->Draw(*draft, *documents->Current(), hierarchy, play, settingsFiles, projectKey,
			                         panels.showScenePanel, panels.showGamePanel, viewportFocused, inspectorError,
			                         placeSceneAssets, &focusedGameViewport, &selectionContext);
			if (!drawn)
			{
				inspectorError = drawn.error;
			}
			if (hierarchy.SelectedId() && hierarchy.SelectedId() != selectionBeforeSceneView)
			{
				selectionContext.SelectGameObject(documents->Current()->Id(), hierarchy.SelectedId());
			}
			if (play.Active() && panels.showInspectorPanel && selectionContext.kind != EditorSelectionKind::Asset)
			{
				DrawRuntimeSceneInspector(*play.GetScene(), hierarchy, &panels.showInspectorPanel, inspectorError,
				                          workspace.get(), play.Resources(), &selectionContext,
				                          documents->Current()->Id(), &project->componentEditors);
			}
		}
	}
	else
	{
		displayedSceneId = {};
		hierarchy.ClearSelection();
		if (selectionContext.kind == EditorSelectionKind::GameObject)
		{
			selectionContext.Clear();
		}
	}
	const bool sceneOpen =
	    documents && documents->Current() &&
	    (documents->Current()->Kind() == ResourceKind::Scene || documents->Current()->Kind() == ResourceKind::Prefab);
	if (!sceneOpen)
	{
		hierarchy.DrawEmpty(&panels.showHierarchyPanel);
		if (sceneViewPanel)
		{
			sceneViewPanel->DrawEmpty(panels.showScenePanel, panels.showGamePanel);
		}
	}
	const bool assetInspectorOpen = documents && documents->Current() &&
	                                    (documents->Current()->Kind() == ResourceKind::Material ||
	                                     documents->Current()->Kind() == ResourceKind::Texture) ||
	                                modelImportView != nullptr;
	if (!sceneOpen && !assetInspectorOpen && selectionContext.kind != EditorSelectionKind::Asset)
	{
		if (panels.showInspectorPanel)
		{
			ImGui::Begin("Inspector", &panels.showInspectorPanel);
			Icons::EmptyInspector();
			ImGui::End();
		}
	}
	if (workspace)
	{
		auto* selectedDocument = assetInspectorPanel.SelectedDocument(selectionContext);
		assetPreview->SetExtensionResolver([this](ManagedEditorContext& context) { ConfigureAssetPreview(context); });
		projectBrowser.ReconcileSelection(selectionContext);
		auto prepared = assetPreview->Prepare(*workspace, projectBrowser, selectionContext,
		                                      selectedDocument ? selectedDocument
		                                      : documents      ? documents->Current()
		                                                       : nullptr,
		                                      ProjectSettingsKey(workspace->ProjectRoot()));
		if (!prepared)
		{
			return prepared;
		}
		if (startupWindow == "Material Preview")
		{
			panels.showInspectorPanel = true;
			assetPreview->Expand();
			startupWindow = "Inspector";
		}
		assetInspectorPanel.Draw(
		    *workspace, projectBrowser, selectionContext, panels.showInspectorPanel,
		    scriptBuildService ? &scriptBuildService->ScriptTypes() : nullptr,
		    [this](const ProjectBrowserEntry& asset)
		    {
			    auto opened = OpenProjectBrowserAsset(asset);
			    workspaceError = opened ? String{} : opened.error;
			    return opened;
		    },
		    [this](const VirtualPath& path) { RequestAssetImport(path, true); },
		    assetPreview->Supported() ? assetPreview->ReservedHeight() : 0,
		    assetPreview->Supported()
		        ? std::function<void(Float32)>(
		              [this](Float32 maximumHeight)
		              {
			              AssetPreviewTextureInput input;
			              if (textureImportView)
			              {
				              input = {textureImportView->SourcePath(), textureImportView->SourceTexture(),
				                       textureImportView->ImportedTexture()};
			              }
			              assetPreview->Draw(*workspace, project->components, &input, maximumHeight);
		              })
		        : std::function<void(Float32)>{},
		    [this]
		    {
			    const auto* entry = projectBrowser.Find(selectionContext.assetPath);
			    auto* document = documents ? documents->Current() : nullptr;
			    if (entry && !entry->folder && workspace->Database())
			    {
				    const auto descriptions = workspace->ImportRuleDescriptions();
				    const auto descriptor = descriptions->FindImporter(
				        PathToUrsaString(PathFromUrsaString(entry->path.relative).extension()));
				    const bool hasImporter =
				        descriptor && (descriptor.value->scriptType || descriptor.value->identity == "ursa.Texture" ||
				                       descriptor.value->identity == "ursa.Model");
				    if (hasImporter)
				    {
					    if (!assetImporterInspector || assetImporterInspector->SourcePath() != entry->path ||
					        assetImporterInspector->Reference().guid != entry->guid)
					    {
						    if (assetImporterInspector)
						    {
							    const auto retained = assetImporterInspector->SaveRecovery();
							    if (!retained)
							    {
								    inspectorError = retained.error;
								    return;
							    }
						    }
						    const auto opened = AssetImporterInspector::Open(*workspace, entry->path);
						    if (!opened)
						    {
							    inspectorError = opened.error;
							    ImGui::TextWrapped("%s", inspectorError.c_str());
							    return;
						    }
						    assetImporterInspector = opened.value;
					    }
					    const auto request = [this](const VirtualPath& path) { RequestAssetImport(path, true); };
					    const auto custom = [this](ManagedEditorContext& context)
					    { return DrawAssetExtension(context); };
					    const bool canApply = !play.Active() && !AssetWorkPending() && !ScriptWorkPending();
					    Result<void> drawn;
					    if (descriptor.value->identity == "ursa.Texture")
					    {
						    if (!textureImportView || textureImportView->SourcePath() != entry->path)
						    {
							    const auto settings = TextureImporter::Settings(*workspace->Database(), entry->path);
							    auto view = settings
							                    ? TextureImportView::Open(entry->path, settings.value)
							                    : Result<std::unique_ptr<TextureImportView>>::Failure(settings.error);
							    if (!view)
							    {
								    inspectorError = view.error;
								    return;
							    }
							    if (textureImportView)
							    {
								    textureImportView->Close(*gui);
							    }
							    textureImportView = std::move(view.value);
							    textureImportView->Reimport(*workspace->Database(), workspace->Importer(), device, *gui,
							                                true);
						    }
						    textureImportView->SetSettingsInspector(assetImporterInspector);
						    drawn = textureImportView->Draw(*workspace->Database(), workspace->Importer(), device, *gui,
						                                    canApply, request, workspace.get(), custom, true);
					    }
					    else if (descriptor.value->identity == "ursa.Model")
					    {
						    if (!modelImportView || modelImportView->SourcePath() != entry->path)
						    {
							    const auto settings = ModelImporter::Settings(*workspace->Database(), entry->path);
							    auto view = settings
							                    ? ModelImportView::Open(entry->path, settings.value)
							                    : Result<std::unique_ptr<ModelImportView>>::Failure(settings.error);
							    if (!view)
							    {
								    inspectorError = view.error;
								    return;
							    }
							    modelImportView = std::move(view.value);
							    modelImportView->Reimport(*workspace->Database(), workspace->Importer(), true);
						    }
						    modelImportView->SetSettingsInspector(assetImporterInspector);
						    std::function<Result<void>()> instantiate;
						    if (!play.Active() && document &&
						        (document->Kind() == ResourceKind::Scene || document->Kind() == ResourceKind::Prefab))
						    {
							    const auto draft = document->Payload<SceneDraft>();
							    if (draft)
							    {
								    instantiate = [this, draft, document]
								    {
									    auto added = modelImportView->Instantiate(*draft);
									    if (added)
									    {
										    document->MarkDirty();
									    }
									    return added;
								    };
							    }
						    }
						    modelImportView->SetObjectSelection(
						        [this](AssetReference reference)
						        {
							        const auto object =
							            workspace->Database()->ImportedObject(reference.guid, reference.localFileId);
							        if (object &&
							            selectionContext.SelectAsset(object.value.sourcePath, object.value.localFileId,
							                                         object.value.kind, reference.guid))
							        {
								        projectBrowser.ReconcileSelection(selectionContext);
							        }
						        });
						    drawn = modelImportView->Draw(*workspace->Database(), workspace->Importer(), canApply,
						                                  instantiate, request, workspace.get(), custom, true);
					    }
					    else
					    {
						    const auto rendered =
						        assetImporterInspector->DrawDefault(request, canApply, workspace.get(), custom);
						    if (!rendered)
						    {
							    drawn = Result<void>::Failure(rendered.error);
						    }
					    }
					    if (!drawn)
					    {
						    inspectorError = drawn.error;
					    }
					    return;
				    }
			    }
			    if (!entry || !document || entry->guid != document->Id() || entry->path != document->Path())
			    {
				    return;
			    }
			    if (document->Kind() == ResourceKind::Material)
			    {
				    ImGuiInspectorUI ui;
				    auto result = DrawMaterialInspector(*document, *documents, *workspace, inspectorError,
				                                        &project->materialInspectors, &ui, true);
				    if (!result)
				    {
					    inspectorError = result.error;
				    }
			    }
			    else if (document->Kind() == ResourceKind::Texture)
			    {
				    auto result = DrawTextureInspector(*document, inspectorError, true);
				    if (!result)
				    {
					    inspectorError = result.error;
				    }
			    }
		    },
		    [this](ManagedEditorContext& context)
		    {
			    context.canEditTarget = context.canEditTarget && !play.Active();
			    return DrawAssetExtension(context);
		    },
		    &project->components,
		    [this](EditorDocument& document, EditorDocuments& owner) -> std::optional<Result<bool>>
		    {
			    const auto draft = document.Payload<MaterialDraft>();
			    const auto shader = draft ? draft->Material().Shader() : nullptr;
			    if (!shader || shader->customEditor.empty() || !project->materialInspectors.Find(shader->customEditor))
			    {
				    return std::nullopt;
			    }
			    ImGuiInspectorUI ui;
			    MaterialInspectorContext context{document, *draft, owner.Session()};
			    return project->materialInspectors.Draw(shader->customEditor, context, ui);
		    },
		    documents.get());
	}
	consolePanel.Draw(
	    panels.showConsolePanel, inspectorError,
	    [this](const LogRecord& record) -> Result<void>
	    {
		    Result<void> resourceResult;
		    VirtualPath resourcePath;
		    if (!record.context.resourcePath.empty())
		    {
			    auto parsedPath = VirtualPath::Parse(record.context.resourcePath);
			    if (!parsedPath)
			    {
				    return Result<void>::Failure(parsedPath.error);
			    }
			    resourcePath = parsedPath.value;
			    if (resourcePath.scheme == projectResourceScheme)
			    {
				    if (const auto* asset = projectBrowser.Find(resourcePath))
				    {
					    const Size separator = asset->folder ? String::npos : asset->path.relative.rfind('/');
					    const String parent = asset->folder               ? asset->path.relative
					                          : separator == String::npos ? String{}
					                                                      : asset->path.relative.substr(0, separator);
					    projectBrowser.NavigateTo(parent);
				    }
				    selectionContext.SelectAsset(resourcePath);
				    resourceResult = OpenEditorAsset(resourcePath);
			    }
			    else
			    {
				    resourceResult = OpenEditorAsset(resourcePath);
			    }
			    if (!resourceResult || record.context.objectId.empty())
			    {
				    return resourceResult;
			    }
		    }
		    if (!record.context.objectId.empty() && documents && documents->Current() &&
		        (documents->Current()->Kind() == ResourceKind::Scene ||
		         documents->Current()->Kind() == ResourceKind::Prefab))
		    {
			    auto id = ResourceId::Parse(record.context.objectId);
			    auto draft = documents->Current()->Payload<SceneDraft>();
			    if (!id || !draft)
			    {
				    return Result<void>::Failure(id ? "No scene document is open" : id.error);
			    }
			    if (!resourcePath.scheme.empty() && documents->Current()->Path() != resourcePath)
			    {
				    return resourceResult;
			    }
			    if (documents->Current()->Kind() == ResourceKind::Scene)
			    {
				    auto object = draft->GetScene().GameObjectById(id.value);
				    if (!object)
				    {
					    return Result<void>::Failure(object.error);
				    }
				    auto selected = hierarchy.Select(draft->GetScene(), object.value);
				    if (selected)
				    {
					    selectionContext.SelectGameObject(documents->Current()->Id(), id.value);
				    }
				    return selected;
			    }
			    auto prefab = draft->GetPrefabAsset();
			    if (!prefab || !prefab->Root())
			    {
				    return Result<void>::Failure("Prefab document has no GameObject hierarchy");
			    }
			    std::function<GameObject::Ptr(const GameObject::Ptr&)> findObject =
			        [&](const GameObject::Ptr& candidate)
			    {
				    if (candidate->Id() == id.value)
				    {
					    return candidate;
				    }
				    for (const GameObject::Ptr& child : candidate->Children())
				    {
					    auto found = findObject(child);
					    if (found)
					    {
						    return found;
					    }
				    }
				    return GameObject::Ptr{};
			    };
			    auto object = findObject(prefab->Root());
			    if (!object)
			    {
				    return Result<void>::Failure("GameObject is not present in the Prefab");
			    }
			    auto selected = hierarchy.Select(*prefab, object);
			    if (selected)
			    {
				    selectionContext.SelectGameObject(documents->Current()->Id(), id.value);
			    }
			    return selected;
		    }
		    return resourcePath.scheme.empty()
		               ? Result<void>::Failure("Log entry has no navigable resource or object context")
		               : resourceResult;
	    },
	    nullptr,
	    [this]
	    {
		    if (play.Active() && !play.Paused())
		    {
			    play.Pause();
		    }
	    },
	    play.Active(), workspace ? &workspace->Index().Filesystem() : nullptr);
	DrawImporterSelectionPrompt();
	if (documents)
	{
		documents->DrawUnsavedPrompt();
	}
	if (applyDefaultTabs)
	{
		// Clicking Reset Layout and a fresh workspace should open the editing tabs.
		if (panels.showProjectPanel)
		{
			ImGui::SetWindowFocus("Project");
		}
		if (panels.showScenePanel && !play.Active() && !startupPlay)
		{
			ImGui::SetWindowFocus("Scene");
		}
	}
	if (!startupWindow.empty() && ImGui::FindWindowByName(startupWindow.c_str()))
	{
		ImGui::SetWindowFocus(startupWindow.c_str());
		startupWindow.clear();
	}
	auto panelStateSaved = panels.Save(workspace.get());
	if (!panelStateSaved)
	{
		workspaceError = panelStateSaved.error;
	}
	ProcessCompletedReferencePickerCancellations(gui ? gui->Context() : nullptr);
	if (pendingPickerSelection && !HasActiveReferencePickerSession(gui ? gui->Context() : nullptr))
	{
		auto selection = std::move(*pendingPickerSelection);
		pendingPickerSelection.reset();
		selectionContext.SelectEntries(std::move(selection.entries), selection.primaryIndex, selection.rangeAnchor);
	}
	return {};
}
} // namespace Ursa::Editor
