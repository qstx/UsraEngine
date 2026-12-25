#pragma once

#include <Scene/Scene.hpp>
#include <Serialization/ComponentRegistry.hpp>
#include <Workspace/EditorSelectionContext.hpp>

namespace Ursa
{
class PrefabAsset;
struct LinkedSceneResource;
} // namespace Ursa

namespace Ursa::Editor
{
class EditorDocuments;
class SceneDraft;

Result<void> DeleteSceneObjects(Scene& scene, const Vector<ResourceId>& selectedIds, ResourceId primaryId,
                                ComponentRegistry& registry, SceneDraft& draft, EditorSelectionContext* selection);
Result<void> DuplicateSceneObjects(Scene& scene, const Vector<ResourceId>& selectedIds, ResourceId primaryId,
                                   ComponentRegistry& registry, EditorDocuments& documents, SceneDraft& draft,
                                   EditorSelectionContext* selection, ResourceId parentOverride = {},
                                   const PrefabAsset* prefabSnapshot = nullptr,
                                   std::shared_ptr<PrefabAsset>* capturedSnapshot = nullptr, bool captureOnly = false,
                                   Vector<Mat4>* capturedWorldTransforms = nullptr,
                                   const Vector<Mat4>* sourceWorldTransforms = nullptr);

Result<void> DeleteGameObjectSelection(Scene& scene, const Vector<ResourceId>& selectedIds, ComponentRegistry& registry,
                                       SceneDraft& draft, EditorSelectionContext* selection = nullptr);
Result<void> DuplicateGameObjectSelection(Scene& scene, const Vector<ResourceId>& selectedIds, ResourceId primaryId,
                                          ComponentRegistry& registry, EditorDocuments& documents, SceneDraft& draft,
                                          EditorSelectionContext* selection = nullptr, ResourceId parentOverride = {},
                                          const PrefabAsset* prefabSnapshot = nullptr,
                                          const Vector<Mat4>* sourceWorldTransforms = nullptr);
Result<std::shared_ptr<PrefabAsset>> CaptureGameObjectSelection(Scene& scene, const Vector<ResourceId>& selectedIds,
                                                                ResourceId primaryId, ComponentRegistry& registry,
                                                                EditorDocuments& documents, SceneDraft& draft,
                                                                Vector<Mat4>* sourceWorldTransforms = nullptr);
Result<void> RecordPrefabDeletionOverrides(LinkedSceneResource& linked, const Vector<ResourceId>& deletedIds);
} // namespace Ursa::Editor
