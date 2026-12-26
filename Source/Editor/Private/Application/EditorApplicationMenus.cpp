#include <Application/EditorApplication.hpp>
#include <ScriptableAssets/ScriptableAssetFile.hpp>
#include <Core/StringInterop.hpp>
#include <Core/Log.hpp>
#include <Ui/EditorIcons.hpp>
#include <Assets/SceneDraft.hpp>
#include <Scripting/DotNet/DotNetHost.hpp>
#include <Assets/MaterialDraft.hpp>
#include <Assets/TextureDraft.hpp>
#include <Ui/ImGuiInspectorUI.hpp>
#include <Inspector/SceneInspectorPanel.hpp>
#include <Inspector/ReferencePicker.hpp>
#include <Scene/Lighting.hpp>
#include <Scene/RenderingComponents.hpp>
#include <Rendering/Pipeline/GraphicsSettings.hpp>
#include <Mesh/Primitive.hpp>
#include <Serialization/PrefabAsset.hpp>
#include <Scripting/ScriptBehaviourComponent.hpp>
#include <Vfs/AssetRoots.hpp>
#include <nlohmann/json.hpp>
#include <imgui_internal.h>

namespace Ursa::Editor
{
void EditorApplication::ResetEditorLayout()
{
	if (!gui)
	{
		return;
	}
	auto cleared = gui->ClearSavedLayout();
	workspaceError = cleared ? String{} : cleared.error;
	if (cleared)
	{
		panels = {};
		ImGui::ClearIniSettings();
		dockLayoutInitialized = false;
	}
}

SceneSelectionCommands EditorApplication::SelectionCommands()
{
	return {clipboard, selectionContext, documents.get(), project ? &project->components : nullptr, play.Active()};
}

void EditorApplication::DrawMainMenuBar()
{
	Icons::SetPanelResetAction([this] { ResetEditorLayout(); });
	const auto title = MainWindowTitle();
	if (window && window->Title() != title)
	{
		window->SetTitle(title);
	}
	const ImGuiIO& windowShortcutInput = ImGui::GetIO();
	const bool editorShortcutsAllowed =
	    !(play.Active() && sceneViewPanel && sceneViewPanel->DisableEditorShortcutsInPlay() &&
	      (viewportFocused || (panels.showGamePanel && sceneViewPanel->WillFocusGameViewOnPlayStart())));
	if (editorShortcutsAllowed && !windowShortcutInput.WantTextInput && windowShortcutInput.KeyCtrl &&
	    !windowShortcutInput.KeyAlt)
	{
		const auto openAndFocus = [](bool& visible, const char* windowName)
		{
			visible = true;
			ImGui::SetWindowFocus(windowName);
		};
		if (windowShortcutInput.KeyShift && ImGui::IsKeyPressed(ImGuiKey_C, false))
		{
			openAndFocus(panels.showConsolePanel, "Console");
		}
		else if (!windowShortcutInput.KeyShift && ImGui::IsKeyPressed(ImGuiKey_1, false))
		{
			openAndFocus(panels.showScenePanel, "Scene");
		}
		else if (!windowShortcutInput.KeyShift && ImGui::IsKeyPressed(ImGuiKey_2, false))
		{
			openAndFocus(panels.showGamePanel, "Game");
		}
		else if (!windowShortcutInput.KeyShift && ImGui::IsKeyPressed(ImGuiKey_3, false))
		{
			openAndFocus(panels.showInspectorPanel, "Inspector");
		}
		else if (!windowShortcutInput.KeyShift && ImGui::IsKeyPressed(ImGuiKey_4, false))
		{
			openAndFocus(panels.showHierarchyPanel, "Hierarchy");
		}
		else if (!windowShortcutInput.KeyShift && ImGui::IsKeyPressed(ImGuiKey_5, false))
		{
			openAndFocus(panels.showProjectPanel, "Project");
		}
	}
	EditorDocument* current = documents ? documents->Current() : nullptr;
	const auto menuCommandContext =
	    EditorCommandContext::Capture(selectionContext, current ? current->Id() : selectionContext.activeDocumentId,
	                                  current ? current->Revision() : selectionContext.revision);
	auto selectChildren = [this, current]() -> Result<void>
	{
		if (play.Active())
		{
			auto* scene = play.GetScene();
			return scene ? hierarchy.SelectChildren(*scene, selectionContext, selectionContext.documentId, true)
			             : Result<void>::Failure("There is no active Play scene");
		}
		auto draft = current ? current->Payload<SceneDraft>() : nullptr;
		if (!draft)
		{
			return Result<void>::Failure("Open a Scene or Prefab to select its children");
		}
		if (current->Kind() == ResourceKind::Scene)
		{
			return hierarchy.SelectChildren(draft->GetScene(), selectionContext, current->Id(), false);
		}
		if (current->Kind() == ResourceKind::Prefab && draft->GetPrefabAsset())
		{
			return hierarchy.SelectChildren(*draft->GetPrefabAsset(), selectionContext, current->Id());
		}
		return Result<void>::Failure("The active document does not contain a selectable Hierarchy");
	};
	auto invertSelection = [this, current]() -> Result<void>
	{
		if (play.Active())
		{
			auto* scene = play.GetScene();
			return scene ? hierarchy.InvertSelection(*scene, selectionContext, selectionContext.documentId, true)
			             : Result<void>::Failure("There is no active Play scene");
		}
		auto draft = current ? current->Payload<SceneDraft>() : nullptr;
		if (!draft)
		{
			return Result<void>::Failure("Open a Scene or Prefab to invert the Hierarchy selection");
		}
		if (current->Kind() == ResourceKind::Scene)
		{
			return hierarchy.InvertSelection(draft->GetScene(), selectionContext, current->Id(), false);
		}
		if (current->Kind() == ResourceKind::Prefab && draft->GetPrefabAsset())
		{
			return hierarchy.InvertSelection(*draft->GetPrefabAsset(), selectionContext, current->Id());
		}
		return Result<void>::Failure("The active document does not contain a selectable Hierarchy");
	};
	auto transformSelectionToView = [this, current](bool alignRotation) -> Result<void>
	{
		if (!sceneViewPanel)
		{
			return Result<void>::Failure("The Scene view is unavailable");
		}
		Scene* scene = nullptr;
		ResourceId documentId;
		const bool playSession = play.Active();
		if (playSession)
		{
			scene = play.GetScene();
			documentId = selectionContext.documentId;
		}
		else if (current && current->Kind() == ResourceKind::Scene)
		{
			auto draft = current->Payload<SceneDraft>();
			if (draft)
			{
				scene = &draft->GetScene();
				documentId = current->Id();
			}
		}
		if (!scene)
		{
			return Result<void>::Failure("Open a Scene to transform its selection to the Scene view");
		}
		auto transformed =
		    sceneViewPanel->TransformSelectionToView(*scene, selectionContext, documentId, playSession, alignRotation);
		if (transformed && !playSession && current)
		{
			current->MarkDirty();
		}
		return transformed;
	};
	const bool hasGameObjectSelection =
	    !selectionContext.entries.empty() &&
	    std::all_of(selectionContext.entries.begin(), selectionContext.entries.end(),
	                [](const auto& entry) { return entry.kind == EditorSelectionKind::GameObject; });
	const bool canCopyGameObjects = SelectionCommands().CanCopy();
	const bool canPasteGameObjects = SelectionCommands().CanPaste();
	const bool canPasteGameObjectsAsChild = SelectionCommands().CanPasteAsChild();
	auto copyGameObjects = [this] { return SelectionCommands().Copy(); };
	auto cutGameObjects = [this] { return SelectionCommands().Cut(); };
	auto pasteGameObjects = [this](bool asChild) { return SelectionCommands().Paste(asChild); };
	const bool hierarchyClipboardInputAllowed =
	    editorShortcutsAllowed && !windowShortcutInput.WantTextInput && !ImGui::IsAnyItemActive() &&
	    (windowShortcutInput.KeyCtrl || windowShortcutInput.KeySuper) && !windowShortcutInput.KeyAlt;
	if (hierarchyClipboardInputAllowed && !windowShortcutInput.KeyShift && canCopyGameObjects &&
	    ImGui::IsKeyPressed(ImGuiKey_X, false))
	{
		auto cut = cutGameObjects();
		workspaceError = cut ? String{} : cut.error;
	}
	if (hierarchyClipboardInputAllowed && !windowShortcutInput.KeyShift && canCopyGameObjects &&
	    ImGui::IsKeyPressed(ImGuiKey_C, false))
	{
		auto copied = copyGameObjects();
		workspaceError = copied ? String{} : copied.error;
	}
	if (hierarchyClipboardInputAllowed && ImGui::IsKeyPressed(ImGuiKey_V, false) && canPasteGameObjects)
	{
		const bool asChild = windowShortcutInput.KeyShift;
		if (!asChild ||
		    (selectionContext.entries.size() == 1 && selectionContext.PrimaryEntry() &&
		     selectionContext.PrimaryEntry()->kind == EditorSelectionKind::GameObject &&
		     selectionContext.PrimaryEntry()->documentId == current->Id() &&
		     !selectionContext.PrimaryEntry()->playSession && !selectionContext.PrimaryEntry()->IsMissing()))
		{
			auto pasted = pasteGameObjects(asChild);
			workspaceError = pasted ? String{} : pasted.error;
		}
	}
	auto createNewScene = [this, current]() -> Result<void>
	{
		if (!documents || !workspace || !project || play.Active())
		{
			return Result<void>::Failure("Create a Scene after opening a project and stopping Play mode");
		}
		auto& filesystem = workspace->Database()->Filesystem();
		for (UInt32 suffix = 0; suffix < 10000; ++suffix)
		{
			const String filename = suffix == 0
			                            ? String("NewScene.ursascene")
			                            : String("NewScene ") + ToUrsaString(std::to_string(suffix)) + ".ursascene";
			auto path = ProjectAssetPath(filename.c_str());
			if (!path)
			{
				return Result<void>::Failure(path.error);
			}
			if (current && current->Path() == path.value)
			{
				continue;
			}
			auto exists = filesystem.Exists(path.value);
			if (!exists)
			{
				return Result<void>::Failure(exists.error);
			}
			auto sidecarExists = filesystem.Exists(VirtualPath{path.value.scheme, path.value.relative + ".meta"});
			if (!sidecarExists)
			{
				return Result<void>::Failure(sidecarExists.error);
			}
			if (exists.value || sidecarExists.value)
			{
				continue;
			}
			auto created = NewSceneDocument(path.value, ResourceKind::Scene, project->components, documents->Session(),
			                                project->editContextSetup);
			if (!created)
			{
				return Result<void>::Failure(created.error);
			}
			return documents->RequestOpen(std::move(created.value));
		}
		return Result<void>::Failure("Could not find an unused Scene path for the new document");
	};
	if (editorShortcutsAllowed && !windowShortcutInput.WantTextInput && windowShortcutInput.KeyCtrl &&
	    !windowShortcutInput.KeyAlt && !windowShortcutInput.KeyShift && ImGui::IsKeyPressed(ImGuiKey_N, false))
	{
		auto created = createNewScene();
		workspaceError = created ? String{} : created.error;
	}
	auto createGameObject = [this, current](const EditorCommandContext& context, bool asChild) -> Result<void>
	{
		if (!current || current->Kind() != ResourceKind::Scene || play.Active())
		{
			return Result<void>::Failure("Open an editable Scene to create a GameObject");
		}
		auto draft = current->Payload<SceneDraft>();
		if (!draft)
		{
			return Result<void>::Failure("The active Scene draft is unavailable");
		}
		GameObject::Ptr parent;
		if (asChild)
		{
			const auto* primary = context.selection.PrimaryEntry();
			if (!primary || primary->kind != EditorSelectionKind::GameObject || primary->documentId != current->Id() ||
			    primary->playSession || primary->IsMissing())
			{
				return Result<void>::Failure("Create Empty Child requires a selected GameObject");
			}
			auto selected = draft->GetScene().GameObjectById(primary->objectId);
			if (!selected)
			{
				return Result<void>::Failure(selected.error);
			}
			parent = selected.value;
		}
		auto created = draft->GetScene().CreateGameObject("GameObject", parent);
		if (!created)
		{
			return Result<void>::Failure(created.error);
		}
		auto identity = draft->GetScene().PersistentId(created.value);
		if (!identity)
		{
			draft->GetScene().DestroyGameObject(created.value);
			return Result<void>::Failure(identity.error);
		}
		hierarchy.Select(draft->GetScene(), created.value);
		selectionContext.SelectGameObject(current->Id(), identity.value);
		current->MarkDirty();
		return {};
	};
	auto createComponentGameObject =
	    [this, current](
	        const char* objectName, LocalTransform transform,
	        const std::function<Result<ComponentId>(Scene&, const GameObject::Ptr&)>& addComponent) -> Result<void>
	{
		if (!documents || !current || current->Kind() != ResourceKind::Scene || play.Active())
		{
			return Result<void>::Failure("Open an editable Scene to create this GameObject");
		}
		auto draft = current->Payload<SceneDraft>();
		if (!draft)
		{
			return Result<void>::Failure("The active Scene draft is unavailable");
		}
		auto& scene = draft->GetScene();
		auto object = scene.CreateGameObject(objectName);
		if (!object)
		{
			return Result<void>::Failure(object.error);
		}
		auto transformed = scene.SetLocalTransform(object.value, transform);
		if (!transformed)
		{
			scene.DestroyGameObject(object.value);
			return Result<void>::Failure(transformed.error);
		}
		auto component = addComponent(scene, object.value);
		if (!component)
		{
			scene.DestroyGameObject(object.value);
			return Result<void>::Failure(component.error);
		}
		auto identity = scene.PersistentId(object.value);
		if (!identity)
		{
			scene.DestroyGameObject(object.value);
			return Result<void>::Failure(identity.error);
		}
		hierarchy.Select(scene, object.value);
		selectionContext.SelectGameObject(current->Id(), identity.value);
		current->MarkDirty();
		return {};
	};
	auto createEmptyParent = [this, current](const EditorCommandContext& context) -> Result<void>
	{
		if (!current || current->Kind() != ResourceKind::Scene || play.Active())
		{
			return Result<void>::Failure("Create Empty Parent requires an editable Scene");
		}
		auto draft = current->Payload<SceneDraft>();
		const auto* primary = context.selection.PrimaryEntry();
		if (!draft || context.selection.entries.size() != 1 || !primary ||
		    primary->kind != EditorSelectionKind::GameObject || primary->documentId != current->Id() ||
		    primary->playSession || primary->IsMissing())
		{
			return Result<void>::Failure("Create Empty Parent requires one selected GameObject");
		}
		auto& scene = draft->GetScene();
		auto child = scene.GameObjectById(primary->objectId);
		if (!child)
		{
			return Result<void>::Failure(child.error);
		}
		auto oldParent = scene.ParentOf(child.value);
		auto oldLocal = scene.GetLocalTransform(child.value);
		if (!oldParent || !oldLocal)
		{
			return Result<void>::Failure(!oldParent ? oldParent.error : oldLocal.error);
		}
		const Vector<GameObject::Ptr> siblings =
		    oldParent.value ? scene.ChildrenOf(oldParent.value).value : scene.RootGameObjects();
		const auto oldPosition = std::find(siblings.begin(), siblings.end(), child.value);
		if (oldPosition == siblings.end())
		{
			return Result<void>::Failure("The selected GameObject is missing from its sibling list");
		}
		const auto oldIndex = static_cast<Ursa::Size>(std::distance(siblings.begin(), oldPosition));
		auto parent = scene.CreateGameObject("GameObject", oldParent.value);
		if (!parent)
		{
			return Result<void>::Failure(parent.error);
		}
		const auto rollback = [&]()
		{
			scene.SetParent(child.value, oldParent.value);
			scene.SetLocalTransform(child.value, oldLocal.value);
			scene.ReorderGameObject(child.value, oldIndex);
			scene.DestroyGameObject(parent.value);
		};
		auto parentTransform = scene.SetLocalTransform(parent.value, oldLocal.value);
		if (!parentTransform)
		{
			scene.DestroyGameObject(parent.value);
			return Result<void>::Failure(parentTransform.error);
		}
		auto reparented = scene.SetParent(child.value, parent.value);
		if (!reparented)
		{
			scene.DestroyGameObject(parent.value);
			return Result<void>::Failure(reparented.error);
		}
		auto resetLocal = scene.SetLocalTransform(child.value, LocalTransform{});
		if (!resetLocal)
		{
			rollback();
			return Result<void>::Failure(resetLocal.error);
		}
		auto reordered = scene.ReorderGameObject(parent.value, oldIndex);
		if (!reordered)
		{
			rollback();
			return Result<void>::Failure(reordered.error);
		}
		auto identity = scene.PersistentId(parent.value);
		if (!identity)
		{
			rollback();
			return Result<void>::Failure(identity.error);
		}
		hierarchy.Select(scene, parent.value);
		selectionContext.SelectGameObject(current->Id(), identity.value);
		current->MarkDirty();
		return {};
	};
	auto reorderGameObjects = [this, current](const EditorCommandContext& context, bool first) -> Result<void>
	{
		if (!current || current->Kind() != ResourceKind::Scene || play.Active() || context.selection.entries.empty())
		{
			return Result<void>::Failure("Sibling ordering requires selected GameObjects in an editable Scene");
		}
		auto draft = current->Payload<SceneDraft>();
		if (!draft)
		{
			return Result<void>::Failure("The active Scene draft is unavailable");
		}
		auto& scene = draft->GetScene();
		struct SiblingGroup
		{
			GameObject::Ptr parent;
			Vector<GameObject::Ptr> original;
			Vector<GameObject::Ptr> selected;
		};
		Vector<SiblingGroup> groups;
		for (const auto& entry : context.selection.entries)
		{
			if (entry.kind != EditorSelectionKind::GameObject || entry.documentId != current->Id() ||
			    entry.playSession || entry.IsMissing())
			{
				return Result<void>::Failure("Sibling ordering requires GameObjects in the current Scene");
			}
			auto object = scene.GameObjectById(entry.objectId);
			auto parent = object ? scene.ParentOf(object.value)
			                     : Result<GameObject::Ptr>::Failure("The selected GameObject no longer exists");
			if (!object || !parent)
			{
				return Result<void>::Failure(!object ? object.error : parent.error);
			}
			auto group = std::find_if(groups.begin(), groups.end(),
			                          [&](const SiblingGroup& candidate) { return candidate.parent == parent.value; });
			if (group == groups.end())
			{
				Vector<GameObject::Ptr> siblings;
				if (parent.value)
				{
					auto children = scene.ChildrenOf(parent.value);
					if (!children)
					{
						return Result<void>::Failure(children.error);
					}
					siblings = std::move(children.value);
				}
				else
				{
					siblings = scene.RootGameObjects();
				}
				groups.push_back({parent.value, siblings, {}});
				group = std::prev(groups.end());
			}
			group->selected.push_back(object.value);
		}
		Vector<Vector<GameObject::Ptr>> reorderedGroups;
		for (const auto& group : groups)
		{
			Vector<GameObject::Ptr> ordered;
			ordered.reserve(group.original.size());
			if (first)
			{
				for (const auto& sibling : group.original)
				{
					if (std::find(group.selected.begin(), group.selected.end(), sibling) != group.selected.end())
					{
						ordered.push_back(sibling);
					}
				}
			}
			for (const auto& sibling : group.original)
			{
				const bool selected =
				    std::find(group.selected.begin(), group.selected.end(), sibling) != group.selected.end();
				if (!selected)
				{
					ordered.push_back(sibling);
				}
			}
			if (!first)
			{
				for (const auto& sibling : group.original)
				{
					if (std::find(group.selected.begin(), group.selected.end(), sibling) != group.selected.end())
					{
						ordered.push_back(sibling);
					}
				}
			}
			reorderedGroups.push_back(std::move(ordered));
		}
		for (Ursa::Size groupIndex = 0; groupIndex < groups.size(); ++groupIndex)
		{
			for (Ursa::Size siblingIndex = 0; siblingIndex < reorderedGroups[groupIndex].size(); ++siblingIndex)
			{
				auto reordered = scene.ReorderGameObject(reorderedGroups[groupIndex][siblingIndex], siblingIndex);
				if (!reordered)
				{
					for (const auto& restoreGroup : groups)
					{
						for (Ursa::Size index = 0; index < restoreGroup.original.size(); ++index)
						{
							scene.ReorderGameObject(restoreGroup.original[index], index);
						}
					}
					return Result<void>::Failure(reordered.error);
				}
			}
		}
		current->MarkDirty();
		return {};
	};
	if (editorShortcutsAllowed && !windowShortcutInput.WantTextInput && windowShortcutInput.KeyCtrl &&
	    windowShortcutInput.KeyShift && !windowShortcutInput.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_N, false))
	{
		auto created = createGameObject(menuCommandContext, false);
		workspaceError = created ? String{} : created.error;
	}
	else if (editorShortcutsAllowed && !windowShortcutInput.WantTextInput && windowShortcutInput.KeyCtrl &&
	         windowShortcutInput.KeyShift && !windowShortcutInput.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_G, false))
	{
		auto created = createEmptyParent(menuCommandContext);
		workspaceError = created ? String{} : created.error;
	}
	else if (editorShortcutsAllowed && !windowShortcutInput.WantTextInput && windowShortcutInput.KeyCtrl &&
	         !windowShortcutInput.KeyAlt && !windowShortcutInput.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Equal, false))
	{
		auto reordered = reorderGameObjects(menuCommandContext, true);
		workspaceError = reordered ? String{} : reordered.error;
	}
	else if (editorShortcutsAllowed && !windowShortcutInput.WantTextInput && windowShortcutInput.KeyCtrl &&
	         !windowShortcutInput.KeyAlt && !windowShortcutInput.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Minus, false))
	{
		auto reordered = reorderGameObjects(menuCommandContext, false);
		workspaceError = reordered ? String{} : reordered.error;
	}
	else if (editorShortcutsAllowed && !windowShortcutInput.WantTextInput && windowShortcutInput.KeyAlt &&
	         windowShortcutInput.KeyShift && !windowShortcutInput.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_N, false))
	{
		auto created = createGameObject(menuCommandContext, true);
		workspaceError = created ? String{} : created.error;
	}
	auto toggleGameObjectActive = [this, current]() -> Result<void>
	{
		if (!current || current->Kind() != ResourceKind::Scene || play.Active())
		{
			return Result<void>::Failure("Toggle Active State requires an editable Scene");
		}
		auto draft = current->Payload<SceneDraft>();
		if (!draft || selectionContext.entries.empty())
		{
			return Result<void>::Failure("Select one or more GameObjects to toggle their active state");
		}
		Vector<std::pair<GameObject::Ptr, bool>> targets;
		for (const auto& entry : selectionContext.entries)
		{
			if (entry.kind != EditorSelectionKind::GameObject || entry.documentId != current->Id() ||
			    entry.playSession || entry.IsMissing())
			{
				return Result<void>::Failure("Toggle Active State requires GameObjects in the current Scene");
			}
			auto object = draft->GetScene().GameObjectById(entry.objectId);
			if (!object)
			{
				return Result<void>::Failure(object.error);
			}
			auto active = object.value->ActiveSelf();
			if (!active)
			{
				return Result<void>::Failure(active.error);
			}
			targets.emplace_back(object.value, active.value);
		}
		Ursa::Size applied = 0;
		for (; applied < targets.size(); ++applied)
		{
			auto changed = draft->GetScene().SetActive(targets[applied].first, !targets[applied].second);
			if (!changed)
			{
				while (applied > 0)
				{
					--applied;
					draft->GetScene().SetActive(targets[applied].first, targets[applied].second);
				}
				return Result<void>::Failure(changed.error);
			}
		}
		current->MarkDirty();
		return {};
	};
	if (editorShortcutsAllowed && !windowShortcutInput.WantTextInput && windowShortcutInput.KeyAlt &&
	    windowShortcutInput.KeyShift && !windowShortcutInput.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A, false))
	{
		auto toggled = toggleGameObjectActive();
		workspaceError = toggled ? String{} : toggled.error;
	}
	if (editorShortcutsAllowed && !windowShortcutInput.WantTextInput && windowShortcutInput.KeyShift &&
	    !windowShortcutInput.KeyCtrl && !windowShortcutInput.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_D, false))
	{
		workspaceError = selectionContext.Clear() ? String{} : String("Selection could not be cleared yet");
	}
	if (editorShortcutsAllowed && !windowShortcutInput.WantTextInput && windowShortcutInput.KeyShift &&
	    !windowShortcutInput.KeyCtrl && !windowShortcutInput.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_C, false))
	{
		if (!selectionContext.entries.empty() &&
		    std::all_of(selectionContext.entries.begin(), selectionContext.entries.end(),
		                [](const auto& entry) { return entry.kind == EditorSelectionKind::GameObject; }))
		{
			auto selected = selectChildren();
			workspaceError = selected ? String{} : selected.error;
		}
	}
	if (editorShortcutsAllowed && !windowShortcutInput.WantTextInput && windowShortcutInput.KeyCtrl &&
	    !windowShortcutInput.KeyShift && !windowShortcutInput.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_I, false))
	{
		const bool gameObjectSelection =
		    std::all_of(selectionContext.entries.begin(), selectionContext.entries.end(),
		                [](const auto& entry) { return entry.kind == EditorSelectionKind::GameObject; });
		if (gameObjectSelection && (play.Active() || (current && (current->Kind() == ResourceKind::Scene ||
		                                                          current->Kind() == ResourceKind::Prefab))))
		{
			auto inverted = invertSelection();
			workspaceError = inverted ? String{} : inverted.error;
		}
	}
	if (editorShortcutsAllowed && hasGameObjectSelection && !windowShortcutInput.WantTextInput &&
	    windowShortcutInput.KeyCtrl && windowShortcutInput.KeyShift && !windowShortcutInput.KeyAlt &&
	    ImGui::IsKeyPressed(ImGuiKey_F, false))
	{
		auto transformed = transformSelectionToView(true);
		workspaceError = transformed ? String{} : transformed.error;
	}
	else if (editorShortcutsAllowed && hasGameObjectSelection && !windowShortcutInput.WantTextInput &&
	         windowShortcutInput.KeyCtrl && windowShortcutInput.KeyAlt && !windowShortcutInput.KeyShift &&
	         ImGui::IsKeyPressed(ImGuiKey_F, false))
	{
		auto transformed = transformSelectionToView(false);
		workspaceError = transformed ? String{} : transformed.error;
	}
	if (ImGui::BeginMainMenuBar())
	{
		ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_TabSelectedOverline), "Ursa Editor");
		ImGui::Separator();
		EditorCommands fileCommands;
		fileCommands.Register({"file.save", "Save", "Ctrl+S",
		                       [this, current](const EditorCommandContext&)
		                       {
			                       return !play.Active() && (current || assetInspectorPanel.HasModifiedSource())
			                                  ? Result<void>{}
			                                  : Result<void>::Failure("There is no writable document or source asset");
		                       },
		                       [this](const EditorCommandContext&)
		                       {
			                       const auto sourceSaved = assetInspectorPanel.SaveSelectedSource(selectionContext);
			                       auto saved = !sourceSaved        ? Result<void>::Failure(sourceSaved.error)
			                                    : sourceSaved.value ? Result<void>{}
			                                    : documents         ? documents->SaveCurrent()
			                                                : Result<void>::Failure("There is no active document");
			                       if (saved)
			                       {
				                       RequestAssetImport();
			                       }
			                       return saved;
		                       }});
		fileCommands.Register({"assets.refresh", "Refresh", "Ctrl+R",
		                       [this](const EditorCommandContext&)
		                       {
			                       return workspace && !play.Active()
			                                  ? Result<void>{}
			                                  : Result<void>::Failure("No editable project is open");
		                       },
		                       [this](const EditorCommandContext&)
		                       {
			                       RequestAssetImport();
			                       auto refreshed = workspace->Refresh();
			                       if (refreshed)
			                       {
				                       refreshed = projectBrowser.Refresh(*workspace);
			                       }
			                       return refreshed;
		                       }});
		fileCommands.Register({"project.rename", "Rename", "F2",
		                       [this](const EditorCommandContext& context)
		                       {
			                       const auto* primary = context.selection.PrimaryEntry();
			                       return workspace && !play.Active() && context.selection.entries.size() == 1 &&
			                                      primary && primary->kind == EditorSelectionKind::Asset &&
			                                      !primary->IsMissing() &&
			                                      primary->assetRole == EditorAssetSelectionRole::Source
			                                  ? Result<void>{}
			                                  : Result<void>::Failure("Rename requires one writable source asset");
		                       },
		                       [this](const EditorCommandContext&)
		                       {
			                       projectBrowserPanel.RequestRenameSelected();
			                       return Result<void>{};
		                       }});
		if (Icons::BeginMenu("File"))
		{
			const bool canCreateScene = workspace && project && documents && !play.Active();
			if (Icons::MenuItem("New Scene", "Ctrl+N", false, canCreateScene))
			{
				auto created = createNewScene();
				workspaceError = created ? String{} : created.error;
			}
			ImGui::Separator();
			const auto canSave = fileCommands.CanExecute("file.save", menuCommandContext, menuCommandContext);
			ImGui::BeginDisabled(!canSave);
			if (Icons::MenuItem("Save", "Ctrl+S"))
			{
				auto saved = fileCommands.Execute("file.save", menuCommandContext, menuCommandContext);
				workspaceError = saved ? String{} : saved.error;
			}
			ImGui::BeginDisabled(!current);
			if (Icons::MenuItem("Close Document"))
			{
				if (HasActiveReferencePickerSession(gui ? gui->Context() : nullptr))
				{
					RequestCancelReferencePickerSessions(gui ? gui->Context() : nullptr,
					                                     [this] { closeDocumentAfterPickerCancellation = true; });
				}
				else
				{
					auto closed = documents->RequestClose();
					workspaceError = closed ? String{} : closed.error;
				}
			}
			ImGui::EndDisabled();
			ImGui::EndDisabled();
			ImGui::Separator();
			if (Icons::MenuItem("Exit"))
			{
				if (assetInspectorPanel.HasModifiedSource())
				{
					exitAfterInspectorPrompt = true;
					EditorSelectionContext next;
					BeforeImporterSelection(next);
				}
				else
				{
					exitRequested = true;
					if (HasActiveReferencePickerSession(gui ? gui->Context() : nullptr))
					{
						RequestCancelReferencePickerSessions(gui ? gui->Context() : nullptr,
						                                     [this] { closeDocumentAfterPickerCancellation = true; });
					}
					else
					{
						const auto closing = documents->RequestClose();
						if (!closing)
						{
							workspaceError = closing.error;
						}
					}
				}
			}
			DrawManagedMenus("File");
			ImGui::EndMenu();
		}
		const auto canReplayInspectorEdit = [this](bool redo)
		{
			return project && documents && !play.Active() && documents->CanReplayInspectorEdit(redo) &&
			       !HasActiveReferencePickerSession(ImGui::GetCurrentContext());
		};
		const auto replayInspectorEdit = [this](bool redo)
		{
			const auto replayed = documents->ReplayInspectorEdit(project->components, redo);
			workspaceError = replayed ? String{} : replayed.error;
		};
		if (Icons::BeginMenu("Edit"))
		{
			if (Icons::MenuItem("Cut", "Ctrl+X", false, canCopyGameObjects))
			{
				auto cut = cutGameObjects();
				workspaceError = cut ? String{} : cut.error;
			}
			if (Icons::MenuItem("Copy", "Ctrl+C", false, canCopyGameObjects))
			{
				auto copied = copyGameObjects();
				workspaceError = copied ? String{} : copied.error;
			}
			if (Icons::MenuItem("Paste", "Ctrl+V", false, canPasteGameObjects))
			{
				auto pasted = pasteGameObjects(false);
				workspaceError = pasted ? String{} : pasted.error;
			}
			if (Icons::MenuItem("Paste as Child", "Ctrl+Shift+V", false, canPasteGameObjectsAsChild))
			{
				auto pasted = pasteGameObjects(true);
				workspaceError = pasted ? String{} : pasted.error;
			}
			ImGui::Separator();
			const bool gameObjectSelection =
			    std::all_of(selectionContext.entries.begin(), selectionContext.entries.end(),
			                [](const auto& entry) { return entry.kind == EditorSelectionKind::GameObject; });
			const bool canInvertSelection =
			    gameObjectSelection && (play.Active() || (current && (current->Kind() == ResourceKind::Scene ||
			                                                          current->Kind() == ResourceKind::Prefab)));
			if (Icons::MenuItem("Invert Selection", "Ctrl+I", false, canInvertSelection))
			{
				auto inverted = invertSelection();
				workspaceError = inverted ? String{} : inverted.error;
			}
			const bool canSelectChildren =
			    !selectionContext.entries.empty() &&
			    (play.Active() ||
			     (current && (current->Kind() == ResourceKind::Scene || current->Kind() == ResourceKind::Prefab))) &&
			    std::all_of(selectionContext.entries.begin(), selectionContext.entries.end(),
			                [](const auto& entry) { return entry.kind == EditorSelectionKind::GameObject; });
			if (Icons::MenuItem("Select Children", "Shift+C", false, canSelectChildren))
			{
				auto selected = selectChildren();
				workspaceError = selected ? String{} : selected.error;
			}
			if (Icons::MenuItem("Deselect All", "Shift+D", false, !selectionContext.entries.empty()))
			{
				workspaceError = selectionContext.Clear() ? String{} : String("Selection could not be cleared yet");
			}
			ImGui::Separator();
			if (Icons::MenuItem("Undo Inspector Edit", "Ctrl+Z", false, canReplayInspectorEdit(false)))
			{
				replayInspectorEdit(false);
			}
			if (Icons::MenuItem("Redo Inspector Edit", "Ctrl+Y", false, canReplayInspectorEdit(true)))
			{
				replayInspectorEdit(true);
			}
			if (Icons::MenuItem("External Tools", nullptr, showExternalTools))
			{
				showExternalTools = !showExternalTools;
			}
			DrawManagedMenus("Edit");
			ImGui::EndMenu();
		}
		if (Icons::BeginMenu("Assets"))
		{
			ImGui::BeginDisabled(!workspace || play.Active());
			Icons::MenuItem("Auto Refresh", nullptr, &autoRefreshAssets);
			if (Icons::MenuItem("Reimport All"))
			{
				RequestAssetImport({}, true);
			}
			const auto canRefresh = fileCommands.CanExecute("assets.refresh", menuCommandContext, menuCommandContext);
			if (Icons::MenuItem("Refresh", "Ctrl+R", false, static_cast<bool>(canRefresh)))
			{
				auto refreshed = fileCommands.Execute("assets.refresh", menuCommandContext, menuCommandContext);
				workspaceError = refreshed ? String{} : refreshed.error;
			}
			if (Icons::BeginMenu("Create"))
			{
				if (Icons::MenuItem("Folder"))
				{
					auto created = CreateProjectFolder();
					workspaceError = created ? String{} : created.error;
				}
				if (Icons::MenuItem("Scene"))
				{
					auto created = CreateProjectAsset(ResourceKind::Scene);
					workspaceError = created ? String{} : created.error;
				}
				if (Icons::MenuItem("Prefab"))
				{
					auto created = CreateProjectAsset(ResourceKind::Prefab);
					workspaceError = created ? String{} : created.error;
				}
				if (Icons::MenuItem("Material"))
				{
					auto created = CreateProjectAsset(ResourceKind::Material);
					workspaceError = created ? String{} : created.error;
				}
				if (Icons::MenuItem("PBR Material"))
				{
					auto created = CreateProjectAsset(ResourceKind::Material, MaterialType::PbrMetallicRoughness);
					workspaceError = created ? String{} : created.error;
				}
				if (Icons::MenuItem("Texture"))
				{
					auto created = CreateProjectAsset(ResourceKind::Texture);
					workspaceError = created ? String{} : created.error;
				}
				if (scriptBuildService)
				{
					Vector<const ScriptTypeDescriptor*> assetTypes;
					for (const ScriptTypeDescriptor& type : scriptBuildService->ScriptTypes())
					{
						if (type.group == ScriptAssemblyGroup::Game && type.kind == ScriptTypeKind::ScriptableObject &&
						    !type.createAssetMenuName.empty())
						{
							assetTypes.push_back(&type);
						}
					}
					std::sort(assetTypes.begin(), assetTypes.end(),
					          [](const ScriptTypeDescriptor* left, const ScriptTypeDescriptor* right)
					          {
						          return left->createAssetMenuOrder != right->createAssetMenuOrder
						                     ? left->createAssetMenuOrder < right->createAssetMenuOrder
						                     : left->createAssetMenuName < right->createAssetMenuName;
					          });
					for (const ScriptTypeDescriptor* type : assetTypes)
					{
						if (Icons::MenuItem(type->createAssetMenuName.c_str()))
						{
							auto created = CreateProjectScriptableAsset(*type, type->createAssetFileName);
							workspaceError = created ? String{} : created.error;
						}
					}
				}
				ImGui::EndMenu();
			}
			const auto canRename = fileCommands.CanExecute("project.rename", menuCommandContext, menuCommandContext);
			ImGui::BeginDisabled(!canRename);
			if (Icons::MenuItem("Rename Selected", "F2"))
			{
				auto renamed = fileCommands.Execute("project.rename", menuCommandContext, menuCommandContext);
				workspaceError = renamed ? String{} : renamed.error;
			}
			ImGui::EndDisabled();
			ImGui::EndDisabled();
			DrawManagedMenus("Assets");
			ImGui::EndMenu();
		}
		if (Icons::BeginMenu("GameObject"))
		{
			const bool canTransformToView = sceneViewPanel && hasGameObjectSelection &&
			                                (play.Active() || (current && current->Kind() == ResourceKind::Scene));
			if (Icons::MenuItem("Align With View", "Ctrl+Shift+F", false, canTransformToView))
			{
				auto transformed = transformSelectionToView(true);
				workspaceError = transformed ? String{} : transformed.error;
			}
			if (Icons::MenuItem("Move To View", "Ctrl+Alt+F", false, canTransformToView))
			{
				auto transformed = transformSelectionToView(false);
				workspaceError = transformed ? String{} : transformed.error;
			}
			ImGui::Separator();
			EditorCommands commands;
			commands.Register({"game-object.create-empty", "Create Empty", "Ctrl+Shift+N",
			                   [current, playing = play.Active()](const EditorCommandContext& context)
			                   {
				                   return current && current->Kind() == ResourceKind::Scene && !playing &&
				                                  context.activeDocumentId == current->Id()
				                              ? Result<void>{}
				                              : Result<void>::Failure("Open an editable Scene to create a GameObject");
			                   },
			                   [createGameObject](const EditorCommandContext& context)
			                   { return createGameObject(context, false); }});
			commands.Register({"game-object.create-cube",
			                   "Cube",
			                   {},
			                   [current, playing = play.Active()](const EditorCommandContext& context)
			                   {
				                   return current && current->Kind() == ResourceKind::Scene && !playing &&
				                                  context.activeDocumentId == current->Id()
				                              ? Result<void>{}
				                              : Result<void>::Failure("Open an editable Scene to create a Cube");
			                   },
			                   [this, current](const EditorCommandContext&)
			                   {
				                   if (!documents || !current)
				                   {
					                   return Result<void>::Failure("The active document service is unavailable");
				                   }
				                   auto draft = current->Payload<SceneDraft>();
				                   if (!draft)
				                   {
					                   return Result<void>::Failure("The active Scene draft is unavailable");
				                   }
				                   auto created =
				                       CreatePrimitive(draft->GetScene(), documents->Session(), PrimitiveType::Cube);
				                   if (!created)
				                   {
					                   return Result<void>::Failure(created.error);
				                   }
				                   auto identity = draft->GetScene().PersistentId(created.value);
				                   if (!identity)
				                   {
					                   draft->GetScene().DestroyGameObject(created.value);
					                   return Result<void>::Failure(identity.error);
				                   }
				                   hierarchy.Select(draft->GetScene(), created.value);
				                   selectionContext.SelectGameObject(current->Id(), identity.value);
				                   current->MarkDirty();
				                   return Result<void>{};
			                   }});
			const auto canCreateSceneObject = [current, playing = play.Active()](const EditorCommandContext& context)
			{
				return current && current->Kind() == ResourceKind::Scene && !playing &&
				               context.activeDocumentId == current->Id()
				           ? Result<void>{}
				           : Result<void>::Failure("Open an editable Scene to create a GameObject");
			};
			commands.Register({"game-object.create-camera",
			                   "Camera",
			                   {},
			                   canCreateSceneObject,
			                   [createComponentGameObject](const EditorCommandContext&)
			                   {
				                   LocalTransform transform;
				                   transform.position = {0.f, 1.f, -10.f};
				                   return createComponentGameObject(
				                       "Camera", transform, [](Scene& scene, const GameObject::Ptr& object)
				                       { return scene.AddComponent<CameraComponent>(object); });
			                   }});
			commands.Register({"game-object.create-directional-light",
			                   "Directional Light",
			                   {},
			                   canCreateSceneObject,
			                   [createComponentGameObject](const EditorCommandContext&)
			                   {
				                   constexpr Float32 halfPiOver180 = 0.008726646259971648f;
				                   const Float32 halfPitch = 50.f * halfPiOver180;
				                   const Float32 halfYaw = -30.f * halfPiOver180;
				                   const Float32 pitchSin = std::sin(halfPitch);
				                   const Float32 pitchCos = std::cos(halfPitch);
				                   const Float32 yawSin = std::sin(halfYaw);
				                   const Float32 yawCos = std::cos(halfYaw);
				                   LocalTransform transform;
				                   transform.rotation = {yawCos * pitchSin, yawSin * pitchCos, -yawSin * pitchSin,
				                                         yawCos * pitchCos};
				                   return createComponentGameObject(
				                       "Directional Light", transform, [](Scene& scene, const GameObject::Ptr& object)
				                       { return scene.AddComponent<DirectionalLightComponent>(object); });
			                   }});
			commands.Register({"game-object.create-point-light",
			                   "Point Light",
			                   {},
			                   canCreateSceneObject,
			                   [createComponentGameObject](const EditorCommandContext&)
			                   {
				                   return createComponentGameObject(
				                       "Point Light", {}, [](Scene& scene, const GameObject::Ptr& object)
				                       { return scene.AddComponent<PointLightComponent>(object); });
			                   }});
			const auto canEditGameObjectSelection =
			    [current, playing = play.Active()](const EditorCommandContext& context)
			{
				const bool valid = !context.selection.entries.empty() &&
				                   std::all_of(context.selection.entries.begin(), context.selection.entries.end(),
				                               [current](const EditorSelectionEntry& entry)
				                               {
					                               return current && entry.kind == EditorSelectionKind::GameObject &&
					                                      entry.documentId == current->Id() && !entry.playSession &&
					                                      !entry.IsMissing();
				                               });
				return current && current->Kind() == ResourceKind::Scene && !playing && valid
				           ? Result<void>{}
				           : Result<void>::Failure("Select editable GameObjects in the current Scene");
			};
			commands.Register({"game-object.toggle-active", "Toggle Active State", "Alt+Shift+A",
			                   canEditGameObjectSelection, [toggleGameObjectActive](const EditorCommandContext&)
			                   { return toggleGameObjectActive(); }});
			commands.Register({"game-object.create-empty-child", "Create Empty Child", "Alt+Shift+N",
			                   canEditGameObjectSelection, [createGameObject](const EditorCommandContext& context)
			                   { return createGameObject(context, true); }});
			const auto canCreateEmptyParent = [canEditGameObjectSelection](const EditorCommandContext& context)
			{
				auto editable = canEditGameObjectSelection(context);
				if (!editable)
				{
					return editable;
				}
				return context.selection.entries.size() == 1
				           ? Result<void>{}
				           : Result<void>::Failure("Create Empty Parent requires one selected GameObject");
			};
			commands.Register({"game-object.create-empty-parent", "Create Empty Parent", "Ctrl+Shift+G",
			                   canCreateEmptyParent, [createEmptyParent](const EditorCommandContext& context)
			                   { return createEmptyParent(context); }});
			commands.Register({"game-object.set-first-sibling", "Set as First Sibling", "Ctrl+=",
			                   canEditGameObjectSelection, [reorderGameObjects](const EditorCommandContext& context)
			                   { return reorderGameObjects(context, true); }});
			commands.Register({"game-object.set-last-sibling", "Set as Last Sibling", "Ctrl+-",
			                   canEditGameObjectSelection, [reorderGameObjects](const EditorCommandContext& context)
			                   { return reorderGameObjects(context, false); }});
			commands.Register({"game-object.duplicate", "Duplicate", "Ctrl+D", canEditGameObjectSelection,
			                   [this, current](const EditorCommandContext& context)
			                   {
				                   if (!documents || !project || !current)
				                   {
					                   return Result<void>::Failure("The active document service is unavailable");
				                   }
				                   auto draft = current->Payload<SceneDraft>();
				                   if (!draft)
				                   {
					                   return Result<void>::Failure("The active Scene draft is unavailable");
				                   }
				                   Vector<ResourceId> ids;
				                   for (const auto& entry : context.selection.entries)
				                   {
					                   ids.push_back(entry.objectId);
				                   }
				                   const auto* primary = context.selection.PrimaryEntry();
				                   auto duplicated = DuplicateGameObjectSelection(
				                       draft->GetScene(), ids, primary ? primary->objectId : ResourceId{},
				                       project->components, *documents, *draft, &selectionContext);
				                   if (duplicated)
				                   {
					                   current->MarkDirty();
				                   }
				                   return duplicated;
			                   }});
			commands.Register({"game-object.delete", "Delete", "Delete", canEditGameObjectSelection,
			                   [this, current](const EditorCommandContext& context)
			                   {
				                   if (!project || !current)
				                   {
					                   return Result<void>::Failure("There is no active Scene document");
				                   }
				                   auto draft = current->Payload<SceneDraft>();
				                   if (!draft)
				                   {
					                   return Result<void>::Failure("The active Scene draft is unavailable");
				                   }
				                   Vector<ResourceId> ids;
				                   for (const auto& entry : context.selection.entries)
				                   {
					                   ids.push_back(entry.objectId);
				                   }
				                   auto removed = DeleteGameObjectSelection(draft->GetScene(), ids, project->components,
				                                                            *draft, &selectionContext);
				                   if (removed)
				                   {
					                   current->MarkDirty();
				                   }
				                   return removed;
			                   }});
			const auto commandContext =
			    current ? EditorCommandContext::Capture(selectionContext, current->Id(), current->Revision())
			            : EditorCommandContext{};
			const auto canCreateObject =
			    commands.CanExecute("game-object.create-empty", commandContext, commandContext);
			ImGui::BeginDisabled(!canCreateObject);
			if (Icons::MenuItem("Create Empty", "Ctrl+Shift+N"))
			{
				const auto executed = commands.Execute("game-object.create-empty", commandContext, commandContext);
				workspaceError = executed ? String{} : executed.error;
			}
			ImGui::EndDisabled();
			if (Icons::BeginMenu("3D Object"))
			{
				const auto canCreateCube =
				    commands.CanExecute("game-object.create-cube", commandContext, commandContext);
				if (Icons::MenuItem("Cube", nullptr, false, static_cast<bool>(canCreateCube)))
				{
					const auto created = commands.Execute("game-object.create-cube", commandContext, commandContext);
					workspaceError = created ? String{} : created.error;
				}
				ImGui::EndMenu();
			}
			const auto canCreateCamera =
			    commands.CanExecute("game-object.create-camera", commandContext, commandContext);
			if (Icons::MenuItem("Camera", nullptr, false, static_cast<bool>(canCreateCamera)))
			{
				const auto created = commands.Execute("game-object.create-camera", commandContext, commandContext);
				workspaceError = created ? String{} : created.error;
			}
			if (Icons::BeginMenu("Light"))
			{
				const auto canCreateDirectional =
				    commands.CanExecute("game-object.create-directional-light", commandContext, commandContext);
				if (Icons::MenuItem("Directional Light", nullptr, false, static_cast<bool>(canCreateDirectional)))
				{
					const auto created =
					    commands.Execute("game-object.create-directional-light", commandContext, commandContext);
					workspaceError = created ? String{} : created.error;
				}
				const auto canCreatePoint =
				    commands.CanExecute("game-object.create-point-light", commandContext, commandContext);
				if (Icons::MenuItem("Point Light", nullptr, false, static_cast<bool>(canCreatePoint)))
				{
					const auto created =
					    commands.Execute("game-object.create-point-light", commandContext, commandContext);
					workspaceError = created ? String{} : created.error;
				}
				ImGui::EndMenu();
			}
			const auto canCreateChild =
			    commands.CanExecute("game-object.create-empty-child", commandContext, commandContext);
			if (Icons::MenuItem("Create Empty Child", "Alt+Shift+N", false, static_cast<bool>(canCreateChild)))
			{
				const auto created = commands.Execute("game-object.create-empty-child", commandContext, commandContext);
				workspaceError = created ? String{} : created.error;
			}
			const auto canCreateParent =
			    commands.CanExecute("game-object.create-empty-parent", commandContext, commandContext);
			if (Icons::MenuItem("Create Empty Parent", "Ctrl+Shift+G", false, static_cast<bool>(canCreateParent)))
			{
				const auto created =
				    commands.Execute("game-object.create-empty-parent", commandContext, commandContext);
				workspaceError = created ? String{} : created.error;
			}
			const auto canDuplicate = commands.CanExecute("game-object.duplicate", commandContext, commandContext);
			if (Icons::MenuItem("Duplicate", "Ctrl+D", false, static_cast<bool>(canDuplicate)))
			{
				const auto duplicated = commands.Execute("game-object.duplicate", commandContext, commandContext);
				workspaceError = duplicated ? String{} : duplicated.error;
			}
			const auto canDelete = commands.CanExecute("game-object.delete", commandContext, commandContext);
			if (Icons::MenuItem("Delete", "Delete", false, static_cast<bool>(canDelete)))
			{
				const auto removed = commands.Execute("game-object.delete", commandContext, commandContext);
				workspaceError = removed ? String{} : removed.error;
			}
			const auto canToggleActive =
			    commands.CanExecute("game-object.toggle-active", commandContext, commandContext);
			if (Icons::MenuItem("Toggle Active State", "Alt+Shift+A", false, static_cast<bool>(canToggleActive)))
			{
				const auto toggled = commands.Execute("game-object.toggle-active", commandContext, commandContext);
				workspaceError = toggled ? String{} : toggled.error;
			}
			const auto canSetFirst =
			    commands.CanExecute("game-object.set-first-sibling", commandContext, commandContext);
			if (Icons::MenuItem("Set as First Sibling", "Ctrl+=", false, static_cast<bool>(canSetFirst)))
			{
				const auto reordered =
				    commands.Execute("game-object.set-first-sibling", commandContext, commandContext);
				workspaceError = reordered ? String{} : reordered.error;
			}
			const auto canSetLast = commands.CanExecute("game-object.set-last-sibling", commandContext, commandContext);
			if (Icons::MenuItem("Set as Last Sibling", "Ctrl+-", false, static_cast<bool>(canSetLast)))
			{
				const auto reordered = commands.Execute("game-object.set-last-sibling", commandContext, commandContext);
				workspaceError = reordered ? String{} : reordered.error;
			}
			DrawManagedMenus("GameObject");
			ImGui::EndMenu();
		}
		if (Icons::BeginMenu("Component"))
		{
			auto draft = current ? current->Payload<SceneDraft>() : nullptr;
			GameObject::Ptr selectedObject;
			ComponentInspectorContext context;
			ComponentLoadContext* loadContext = nullptr;
			std::unique_ptr<ComponentLoadContext> ownedLoadContext;
			if (draft && current->Kind() == ResourceKind::Scene)
			{
				context.scene = &draft->GetScene();
				auto selected = hierarchy.SelectedGameObject(*context.scene);
				if (selected)
				{
					selectedObject = selected.value;
					context.roots = context.scene->RootGameObjects();
				}
			}
			else if (draft && current->Kind() == ResourceKind::Prefab)
			{
				context.prefab = draft->GetPrefabAsset();
				if (context.prefab)
				{
					auto selected = hierarchy.SelectedGameObject(*context.prefab);
					if (selected)
					{
						selectedObject = selected.value;
						context.roots = {context.prefab->Root()};
					}
				}
			}
			if (draft && selectedObject && documents)
			{
				context.object = selectedObject;
				ownedLoadContext = std::make_unique<ComponentLoadContext>(documents->Session());
				loadContext = ownedLoadContext.get();
				context.loadContext = loadContext;
				if (draft->ContextSetup())
				{
					auto prepared = draft->ContextSetup()(*loadContext);
					if (!prepared)
					{
						inspectorError = prepared.error;
					}
				}
			}
			Vector<ComponentTypeDescriptor> types = project->componentEditors.Types();
			std::sort(types.begin(), types.end(),
			          [](const auto& left, const auto& right)
			          {
				          return left.category == right.category ? left.displayName < right.displayName
				                                                 : left.category < right.category;
			          });
			String category;
			for (const auto& type : types)
			{
				if (type.category != category)
				{
					if (!category.empty())
					{
						ImGui::EndMenu();
					}
					category = type.category;
					if (!Icons::BeginMenu(category.c_str()))
					{
						category.clear();
						continue;
					}
				}
				auto available = selectedObject ? project->componentEditors.CanCreate(type.type, context)
				                                : Result<void>::Failure("Select a GameObject first");
				ImGui::BeginDisabled(!available || play.Active());
				if (Icons::MenuItem(type.displayName.c_str()))
				{
					auto created = project->componentEditors.Create(type.type, context);
					workspaceError = created ? String{} : created.error;
					if (created && current)
					{
						selectionContext.SelectGameObject(current->Id(), selectedObject->Id());
						current->MarkDirty();
					}
				}
				ImGui::EndDisabled();
			}
			if (!category.empty())
			{
				ImGui::EndMenu();
			}
			DrawManagedMenus("Component");
			ImGui::EndMenu();
		}
		if (Icons::BeginMenu("Window"))
		{
			if (Icons::MenuItem("Project Graphics Settings", nullptr, showGraphicsSettings))
			{
				showGraphicsSettings = !showGraphicsSettings;
			}
			if (Icons::MenuItem("Tags and Layers", nullptr, showTagLayerSettings))
			{
				showTagLayerSettings = !showTagLayerSettings;
			}
			ImGui::Separator();
			if (Icons::MenuItem("Reset Layout"))
			{
				ResetEditorLayout();
			}
			ImGui::Separator();
			const auto openPanel = [](bool& visible, const char* windowName)
			{
				visible = true;
				ImGui::SetWindowFocus(windowName);
			};
			if (Icons::MenuItem("Project", "Ctrl+5"))
			{
				openPanel(panels.showProjectPanel, "Project");
			}
			if (Icons::MenuItem("Hierarchy", "Ctrl+4"))
			{
				openPanel(panels.showHierarchyPanel, "Hierarchy");
			}
			if (Icons::MenuItem("Inspector", "Ctrl+3"))
			{
				openPanel(panels.showInspectorPanel, "Inspector");
			}
			if (Icons::MenuItem("Scene", "Ctrl+1"))
			{
				openPanel(panels.showScenePanel, "Scene");
			}
			if (Icons::MenuItem("Game", "Ctrl+2"))
			{
				openPanel(panels.showGamePanel, "Game");
			}
			if (Icons::MenuItem("Console", "Ctrl+Shift+C"))
			{
				openPanel(panels.showConsolePanel, "Console");
			}
			DrawManagedMenus("Window");
			ImGui::EndMenu();
		}
		if (Icons::BeginMenu("Help"))
		{
			Icons::MenuItem("Ursa Editor Documentation", nullptr, false, false);
			Icons::MenuItem("About Ursa Editor", nullptr, false, false);
			DrawManagedMenus("Help");
			ImGui::EndMenu();
		}
		auto makeToolContext = [&]()
		{
			EditorToolContext context;
			context.document = const_cast<EditorDocument*>(current);
			if (documents)
			{
				context.resources = &documents->Session();
			}
			if (!current)
			{
				return context;
			}
			auto draft = current->Payload<SceneDraft>();
			if (!draft)
			{
				return context;
			}
			if (current->Kind() == ResourceKind::Prefab)
			{
				context.prefab = draft->GetPrefabAsset();
				if (context.prefab)
				{
					auto selected = hierarchy.SelectedGameObject(*context.prefab);
					if (selected)
					{
						context.selection.push_back(selected.value);
					}
				}
			}
			else if (current->Kind() == ResourceKind::Scene)
			{
				context.scene = &draft->GetScene();
				auto selected = hierarchy.SelectedGameObject(*context.scene);
				if (selected)
				{
					context.selection.push_back(selected.value);
				}
			}
			return context;
		};
		if (Icons::BeginMenu("Tools"))
		{
			auto context = makeToolContext();
			auto registeredTools = project->tools.Tools();
			std::sort(registeredTools.begin(), registeredTools.end(),
			          [](const EditorToolDescriptor& left, const EditorToolDescriptor& right)
			          {
				          return left.category == right.category ? left.displayName < right.displayName
				                                                 : left.category < right.category;
			          });
			String category;
			for (const auto& tool : registeredTools)
			{
				if (tool.category != category)
				{
					if (!category.empty())
					{
						ImGui::EndMenu();
					}
					category = tool.category;
					if (!Icons::BeginMenu(category.c_str()))
					{
						category.clear();
						continue;
					}
				}
				auto available = project->tools.CanExecute(tool.id, context);
				ImGui::BeginDisabled(play.Active() || !available);
				if (Icons::MenuItem(tool.displayName.c_str()))
				{
					activeEditorTool = tool.id;
				}
				ImGui::EndDisabled();
			}
			if (!category.empty())
			{
				ImGui::EndMenu();
			}
			DrawManagedMenus("Tools");
			ImGui::EndMenu();
		}
		Set<String> managedMenuRoots;
		for (const auto& extension : managedExtensions)
		{
			const String root = extension.path.substr(0, extension.path.find('/'));
			if (!root.empty() && root != "Tools" && root != "Scripts" && root != "File" && root != "Edit" &&
			    root != "Assets" && root != "GameObject" && root != "Component" && root != "Window" && root != "Help" &&
			    (extension.kind == ManagedExtensionKind::Menu || extension.kind == ManagedExtensionKind::Window))
			{
				managedMenuRoots.insert(root);
			}
		}
		for (const String& root : managedMenuRoots)
		{
			if (Icons::BeginMenu(root.c_str()))
			{
				DrawManagedMenus(root);
				ImGui::EndMenu();
			}
		}
		if (scriptBuildService && Icons::BeginMenu("Scripts"))
		{
			const bool compiling = scriptBuildJob.valid() || scriptCheckJob.valid() || scriptIdeJob.valid();
			ImGui::BeginDisabled(compiling || play.Active());
			if (Icons::MenuItem("Compile Scripts"))
			{
				CompileScripts();
			}
			ImGui::EndDisabled();
			ImGui::BeginDisabled(scriptIdeJob.valid() || scriptEditorJob.valid() || ideGenerationRequested);
			if (Icons::MenuItem("Open C# Project"))
			{
				auto opened = OpenCSharpProject();
				scriptIdeStatus = opened ? String("等待打开 C# 工程……") : opened.error;
			}
			if (Icons::MenuItem("Regenerate C# Project"))
			{
				auto generated = OpenCSharpProject({}, 1, 1, false);
				scriptIdeStatus = generated ? String("等待重新生成 C# 工程……") : generated.error;
				showExternalTools = true;
			}
			ImGui::EndDisabled();
			DrawManagedMenus("Scripts");
			ImGui::EndMenu();
		}
		if (workspace)
		{
			const auto name = PathToUrsaString(workspace->ProjectRoot().filename());
			const float position = ImGui::GetWindowWidth() - ImGui::CalcTextSize(name.c_str()).x - 14.f;
			if (position > ImGui::GetCursorPosX() + 16.f)
			{
				ImGui::SetCursorPosX(position);
				ImGui::TextDisabled("%s", name.c_str());
			}
		}
		ImGui::EndMainMenuBar();
		if (editorShortcutsAllowed && !ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive())
		{
			const bool historyShortcut =
			    windowShortcutInput.KeyCtrl && !windowShortcutInput.KeyAlt &&
			    !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
			const bool pressedZ = historyShortcut && ImGui::IsKeyPressed(ImGuiKey_Z, false);
			if (pressedZ && !windowShortcutInput.KeyShift && canReplayInspectorEdit(false))
			{
				replayInspectorEdit(false);
			}
			else if (((pressedZ && windowShortcutInput.KeyShift) ||
			          (historyShortcut && !windowShortcutInput.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Y, false))) &&
			         canReplayInspectorEdit(true))
			{
				replayInspectorEdit(true);
			}
			if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false))
			{
				auto saved = fileCommands.Execute("file.save", menuCommandContext, menuCommandContext);
				workspaceError = saved ? String{} : saved.error;
			}
			if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_R, false))
			{
				auto refreshed = fileCommands.Execute("assets.refresh", menuCommandContext, menuCommandContext);
				workspaceError = refreshed ? String{} : refreshed.error;
			}
		}
	}
	DrawPlayToolbar(current);
}

Result<void> EditorApplication::ApplyGraphicsSettings(AssetReference pipeline)
{
	if (!workspace)
	{
		return Result<void>::Failure("Open a project before changing Graphics settings");
	}
	VirtualFileSystem& files = workspace->Index().Filesystem();
	const auto settingsPath = VirtualPath::Parse(Rendering::graphicsSettingsSource);
	if (!settingsPath)
	{
		return Result<void>::Failure(settingsPath.error);
	}
	if (!files.CheckWritable(settingsPath.value))
	{
		return Result<void>::Failure("Project Graphics settings are read-only");
	}
	auto previous = Rendering::ReadGraphicsSettings(files);
	if (!previous)
	{
		return Result<void>::Failure(previous.error);
	}
	if (pipeline.guid)
	{
		if (!scriptBuildService)
		{
			return Result<void>::Failure("Project C# type catalog is unavailable");
		}
		auto valid = Rendering::ValidatePipelineAsset(files, workspace->AssetResolver(),
		                                              scriptBuildService->ScriptTypes(), pipeline);
		if (!valid)
		{
			return valid;
		}
	}
	if (!managedHost || !editingScriptSession || !scriptBuildService)
	{
		return Result<void>::Failure("Reload the project scripts before applying Graphics settings");
	}
	auto configured = managedHost->ConfigureRenderPipeline(editingScriptSession, pipeline);
	if (!configured)
	{
		String label = "Default Universal";
		if (pipeline.guid)
		{
			auto path = workspace->Database()->SourcePath(pipeline.guid);
			label = path ? path.value.ToString() : pipeline.guid.ToString();
		}
		return Result<void>::Failure("Render pipeline candidate " + label + " failed: " + configured.error);
	}
	auto saved = Rendering::SaveGraphicsSettings(files, {pipeline},
	                                             [&](AssetReference candidate)
	                                             {
		                                             return Rendering::ValidatePipelineAsset(
		                                                 files, workspace->AssetResolver(),
		                                                 scriptBuildService->ScriptTypes(), candidate);
	                                             });
	if (!saved)
	{
		auto restored = managedHost->ConfigureRenderPipeline(editingScriptSession, previous.value.renderPipeline);
		if (!restored)
		{
			return Result<void>::Failure(saved.error + "; previous pipeline could not be restored: " + restored.error);
		}
		return saved;
	}
	graphicsSettingsCandidate = pipeline;
	if (assetPreview)
	{
		assetPreview->Reload(true);
	}
	RequestAssetImport();
	return {};
}

void EditorApplication::DrawGraphicsSettings()
{
	if (!showGraphicsSettings)
	{
		return;
	}
	if (!ImGui::Begin("Project Graphics Settings", &showGraphicsSettings))
	{
		ImGui::End();
		return;
	}
	if (!workspace)
	{
		ImGui::TextDisabled("Open a project to configure its render pipeline.");
		ImGui::End();
		return;
	}
	const String projectKey = PathToUrsaString(workspace->ProjectRoot());
	if (graphicsSettingsProject != projectKey)
	{
		graphicsSettingsProject = projectKey;
		graphicsSettingsCandidate = {};
		graphicsSettingsDiagnostic.clear();
		auto settings = Rendering::ReadGraphicsSettings(workspace->Index().Filesystem());
		if (settings)
		{
			graphicsSettingsCandidate = settings.value.renderPipeline;
			if (graphicsSettingsCandidate.guid && scriptBuildService)
			{
				auto valid =
				    Rendering::ValidatePipelineAsset(workspace->Index().Filesystem(), workspace->AssetResolver(),
				                                     scriptBuildService->ScriptTypes(), graphicsSettingsCandidate);
				if (!valid)
				{
					graphicsSettingsDiagnostic = valid.error;
				}
			}
		}
		else
		{
			graphicsSettingsDiagnostic = settings.error;
		}
	}
	ImGui::TextUnformatted("Default Render Pipeline");
	String selectedLabel = "Default Universal";
	if (graphicsSettingsCandidate.guid)
	{
		selectedLabel = "Missing or invalid pipeline " + graphicsSettingsCandidate.guid.ToString() + ":" +
		                ToUrsaString(std::to_string(graphicsSettingsCandidate.localFileId));
		if (workspace->Database())
		{
			auto path = workspace->Database()->SourcePath(graphicsSettingsCandidate.guid);
			if (path)
			{
				selectedLabel = path.value.FileName();
			}
		}
	}
	if (ImGui::BeginCombo("##DefaultRenderPipeline", selectedLabel.c_str()))
	{
		if (ImGui::Selectable("Default Universal", !graphicsSettingsCandidate.guid))
		{
			graphicsSettingsCandidate = {};
		}
		if (workspace->Database() && scriptBuildService)
		{
			for (const AssetRecord& record : workspace->Database()->Assets())
			{
				if (record.metadata.folder || PathFromUrsaString(record.path.relative).extension() != ".ursaasset")
				{
					continue;
				}
				auto asset =
				    LoadScriptableAssetSource(workspace->Index().Filesystem(), record.path, record.metadata.guid);
				if (!asset)
				{
					continue;
				}
				auto type =
				    std::find_if(scriptBuildService->ScriptTypes().begin(), scriptBuildService->ScriptTypes().end(),
				                 [&](const ScriptTypeDescriptor& descriptor)
				                 { return descriptor.scriptType == asset.value.TypeId(); });
				if (type == scriptBuildService->ScriptTypes().end() || !type->isRenderPipeline)
				{
					continue;
				}
				AssetReference reference{record.metadata.guid, asset.value.LocalFileId()};
				auto valid =
				    Rendering::ValidatePipelineAsset(workspace->Index().Filesystem(), workspace->AssetResolver(),
				                                     scriptBuildService->ScriptTypes(), reference);
				if (!valid)
				{
					continue;
				}
				const String label = record.path.ToString() + "##" + record.metadata.guid.ToString();
				if (ImGui::Selectable(label.c_str(),
				                      reference.guid == graphicsSettingsCandidate.guid &&
				                          reference.localFileId == graphicsSettingsCandidate.localFileId))
				{
					graphicsSettingsCandidate = reference;
				}
			}
		}
		ImGui::EndCombo();
	}
	ImGui::BeginDisabled(AssetWorkPending() || !workspace->Database());
	if (Icons::Button("Apply Graphics Settings"))
	{
		auto applied = ApplyGraphicsSettings(graphicsSettingsCandidate);
		graphicsSettingsDiagnostic = applied ? String{} : applied.error;
	}
	ImGui::EndDisabled();
	if (AssetWorkPending())
	{
		ImGui::TextDisabled("Wait for asset import to finish before applying the current selection.");
	}
	if (!graphicsSettingsDiagnostic.empty())
	{
		ImGui::TextWrapped("%s", graphicsSettingsDiagnostic.c_str());
	}
	ImGui::End();
}

void EditorApplication::DrawTagLayerSettings()
{
	if (!workspace)
	{
		if (showTagLayerSettings)
		{
			if (ImGui::Begin("Tags and Layers", &showTagLayerSettings))
			{
				ImGui::TextDisabled("Open a project to configure its tags and layers.");
			}
			ImGui::End();
		}
		return;
	}
	const String projectKey = PathToUrsaString(workspace->ProjectRoot());
	if (tagLayerSettingsProject != projectKey)
	{
		tagLayerSettingsProject = projectKey;
		tagLayerSettings = ProjectTagLayerSettings::Defaults();
		tagLayerSettingsDiagnostic.clear();
		auto loaded = ProjectTagLayerSettings::Read(workspace->Index().Filesystem());
		if (loaded)
		{
			tagLayerSettings = std::move(loaded.value);
		}
		else
		{
			tagLayerSettingsDiagnostic = loaded.error;
		}
		selectedTagIndex = 0;
		tagInput.fill('\0');
		tagEditInput.fill('\0');
		for (Size index = 0; index < tagLayerSettings.layers.size(); ++index)
		{
			const auto& name = tagLayerSettings.layers[index];
			std::memcpy(layerEditInputs[index].data(), name.data(), std::min<Size>(name.size(), 64));
			layerEditInputs[index][std::min<Size>(name.size(), 64)] = '\0';
		}
	}
	if (!showTagLayerSettings)
	{
		return;
	}
	if (!ImGui::Begin("Tags and Layers", &showTagLayerSettings))
	{
		ImGui::End();
		return;
	}
	const auto saveCandidate = [&](const ProjectTagLayerSettings& candidate) -> Result<void>
	{
		auto saved = candidate.Save(workspace->Index().Filesystem());
		if (saved)
		{
			tagLayerSettings = candidate;
			tagLayerSettingsDiagnostic.clear();
		}
		else
		{
			tagLayerSettingsDiagnostic = saved.error;
		}
		return saved;
	};
	if (ImGui::BeginTabBar("##TagsLayersTabs"))
	{
		const ImGuiTabItemFlags tagTabFlags = requestedTagLayerSettingsTab == 0 ? ImGuiTabItemFlags_SetSelected : 0;
		if (ImGui::BeginTabItem("Tags", nullptr, tagTabFlags))
		{
			if (requestedTagLayerSettingsTab == 0)
			{
				requestedTagLayerSettingsTab = -1;
			}
			ImGui::TextDisabled("Tags assigned to GameObjects in this project.");
			ImGui::BeginChild("##TagList", ImVec2(0.f, 145.f), ImGuiChildFlags_Borders);
			for (Size index = 0; index < tagLayerSettings.tags.size(); ++index)
			{
				ImGui::PushID(static_cast<int>(index));
				if (ImGui::Selectable(tagLayerSettings.tags[index].c_str(),
				                      selectedTagIndex == static_cast<int>(index)))
				{
					selectedTagIndex = static_cast<int>(index);
					std::memset(tagEditInput.data(), 0, tagEditInput.size());
					std::memcpy(tagEditInput.data(), tagLayerSettings.tags[index].data(),
					            std::min<Size>(tagLayerSettings.tags[index].size(), tagEditInput.size() - 1));
				}
				ImGui::PopID();
			}
			ImGui::EndChild();
			ImGui::BeginDisabled(selectedTagIndex <= 0 ||
			                     static_cast<Size>(selectedTagIndex) >= tagLayerSettings.tags.size());
			ImGui::SetNextItemWidth(220.f);
			ImGui::InputText("Selected tag", tagEditInput.data(), tagEditInput.size());
			if (ImGui::Button("Rename") && selectedTagIndex > 0 &&
			    static_cast<Size>(selectedTagIndex) < tagLayerSettings.tags.size())
			{
				auto candidate = tagLayerSettings;
				candidate.tags[static_cast<Size>(selectedTagIndex)] = ToUrsaString(tagEditInput.data());
				saveCandidate(candidate);
			}
			ImGui::SameLine();
			if (ImGui::Button("Remove") && selectedTagIndex > 0 &&
			    static_cast<Size>(selectedTagIndex) < tagLayerSettings.tags.size())
			{
				auto candidate = tagLayerSettings;
				candidate.tags.erase(candidate.tags.begin() + selectedTagIndex);
				selectedTagIndex = 0;
				saveCandidate(candidate);
			}
			ImGui::EndDisabled();
			ImGui::SetNextItemWidth(220.f);
			ImGui::InputText("##NewTag", tagInput.data(), tagInput.size());
			ImGui::SameLine();
			if (ImGui::Button("Add Tag"))
			{
				auto candidate = tagLayerSettings;
				candidate.tags.push_back(ToUrsaString(tagInput.data()));
				if (saveCandidate(candidate))
				{
					tagInput.fill('\0');
					selectedTagIndex = static_cast<int>(candidate.tags.size() - 1);
					std::memcpy(tagEditInput.data(), candidate.tags.back().data(), candidate.tags.back().size());
				}
			}
			ImGui::EndTabItem();
		}
		const ImGuiTabItemFlags layerTabFlags = requestedTagLayerSettingsTab == 1 ? ImGuiTabItemFlags_SetSelected : 0;
		if (ImGui::BeginTabItem("Layers", nullptr, layerTabFlags))
		{
			if (requestedTagLayerSettingsTab == 1)
			{
				requestedTagLayerSettingsTab = -1;
			}
			ImGui::TextDisabled("Layer indices are stable and range from 0 to 31.");
			if (ImGui::BeginTable("##LayerTable", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerH))
			{
				ImGui::TableSetupColumn("Index", ImGuiTableColumnFlags_WidthFixed, 58.f);
				ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
				for (Size index = 0; index < tagLayerSettings.layers.size(); ++index)
				{
					ImGui::TableNextRow();
					ImGui::TableSetColumnIndex(0);
					ImGui::Text("%zu", index);
					ImGui::TableSetColumnIndex(1);
					ImGui::PushID(static_cast<int>(index));
					ImGui::SetNextItemWidth(-FLT_MIN);
					const bool fixedDefault = index == 0;
					ImGui::BeginDisabled(fixedDefault);
					const bool edited =
					    ImGui::InputText("##LayerName", layerEditInputs[index].data(), layerEditInputs[index].size());
					ImGui::EndDisabled();
					if (!fixedDefault && edited && ImGui::IsItemDeactivatedAfterEdit())
					{
						auto candidate = tagLayerSettings;
						candidate.layers[index] = ToUrsaString(layerEditInputs[index].data());
						if (!saveCandidate(candidate))
						{
							const auto& previous = tagLayerSettings.layers[index];
							std::memset(layerEditInputs[index].data(), 0, layerEditInputs[index].size());
							std::memcpy(layerEditInputs[index].data(), previous.data(), previous.size());
						}
					}
					ImGui::PopID();
				}
				ImGui::EndTable();
			}
			ImGui::EndTabItem();
		}
		ImGui::EndTabBar();
	}
	if (!tagLayerSettingsDiagnostic.empty())
	{
		ImGui::TextWrapped("%s", tagLayerSettingsDiagnostic.c_str());
	}
	ImGui::End();
}
} // namespace Ursa::Editor
