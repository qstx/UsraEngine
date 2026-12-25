#pragma once

#include <Serialization/SerializedObject.hpp>
#include <Workspace/EditorSelectionContext.hpp>

namespace Ursa::Editor
{
Result<nlohmann::json> CaptureGameObjectProperties(const GameObject::Ptr& object);
Result<nlohmann::json> ApplyGameObjectProperties(const GameObject::Ptr& object, const nlohmann::json& payload);
Result<std::unique_ptr<SerializedObject>> CreateGameObjectSerializedObject(GameObject::Ptr object);
Result<SerializedObjectGroup> CreateGameObjectGroup(const Vector<GameObject::Ptr>& objects,
                                                    const GameObject::Ptr& primary,
                                                    Vector<std::unique_ptr<SerializedObject>>& serializedTargets);
Result<std::unique_ptr<SerializedObject>> CreateGameObjectSerializedProperties(GameObject::Ptr object);
void CollectPrefabGameObjects(const GameObject::Ptr& root, const Vector<ResourceId>& selectedIds,
                              Vector<GameObject::Ptr>& objects);
Result<Vector<GameObject::Ptr>> SelectedSceneObjects(Scene& scene, const GameObject::Ptr& primary,
                                                     const EditorSelectionContext* selection, ResourceId documentId);
String GameObjectGroupEditKey(ResourceId documentId, const Vector<GameObject::Ptr>& targets);
} // namespace Ursa::Editor
