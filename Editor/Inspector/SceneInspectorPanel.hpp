#pragma once

#include <Assets/SceneDraft.hpp>
#include <Inspector/SceneInspectorComponentOperations.hpp>
#include <Inspector/SceneInspectorGameObjectProperties.hpp>
#include <Inspector/SceneInspectorObjectOperations.hpp>
#include <Serialization/SerializedObject.hpp>
#include <Workspace/EditorSelectionContext.hpp>
#include <Workspace/ProjectTagLayerSettings.hpp>
#include <functional>

namespace Ursa
{
class PrefabAsset;
}

namespace Ursa::Editor
{
class EditorDocuments;
using ManagedPropertyGroupCommit =
    std::function<Result<void>(SerializedObjectGroup&, const String&, const Vector<bool>&)>;
using ManagedTransformInspector =
    std::function<Result<bool>(const Vector<GameObject::Ptr>&, Size, SerializedObject*, SerializedObjectGroup&, Scene*,
                               ComponentLoadContext*, ManagedPropertyGroupCommit)>;
using ManagedTransformActionsInspector =
    std::function<Result<bool>(const Vector<GameObject::Ptr>&, Size, SerializedObject*, SerializedObjectGroup&, Scene*,
                               ComponentLoadContext*, ManagedPropertyGroupCommit)>;
using ManagedGameObjectHeaderInspector = std::function<Result<bool>(
    const Vector<GameObject::Ptr>&, Size, SerializedObject*, SerializedObjectGroup&, Scene*, ComponentLoadContext*,
    ManagedPropertyGroupCommit, const ProjectTagLayerSettings&, std::function<void(bool)>)>;

Result<bool> DrawSceneInspector(
    EditorDocument& document, EditorHierarchy& hierarchy, EditorDocuments& documents, ProjectWorkspace& workspace,
    const ProjectTagLayerSettings& tagLayerSettings, ComponentRegistry& registry, ComponentEditors& componentEditors,
    String& diagnostic, const Vector<ScriptTypeDescriptor>* scriptTypes = nullptr, bool* hierarchyOpen = nullptr,
    bool* inspectorOpen = nullptr, bool drawInspector = true, EditorSelectionContext* selection = nullptr,
    EditorHierarchy::AssetDropAction assetDrop = {}, std::function<void(bool)> openTagLayerSettings = {},
    bool canCopyGameObjects = false, bool canPasteGameObjectsAsChild = false,
    EditorHierarchy::CopySelectionAction copyGameObjects = {}, EditorHierarchy::CutSelectionAction cutGameObjects = {},
    EditorHierarchy::PasteAsChildAction pasteGameObjectsAsChild = {},
    ManagedTransformInspector managedTransformInspector = {},
    ManagedTransformActionsInspector managedTransformActionsInspector = {},
    ManagedGameObjectHeaderInspector managedGameObjectHeaderInspector = {});

void DrawRuntimeSceneInspector(Scene& scene, EditorHierarchy& hierarchy, bool* inspectorOpen, String& diagnostic,
                               ProjectWorkspace* workspace = nullptr, ResourceSession* resources = nullptr,
                               EditorSelectionContext* selection = nullptr, ResourceId documentId = {},
                               ComponentEditors* componentEditors = nullptr);
} // namespace Ursa::Editor
