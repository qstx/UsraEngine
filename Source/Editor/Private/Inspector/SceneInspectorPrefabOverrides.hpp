#pragma once

#include <Serialization/SerializedObject.hpp>
#include <functional>

namespace Ursa::Editor
{
class SceneDraft;
using SceneInspectorGroupCommitObserver =
    std::function<Result<void>(const SerializedObjectGroup&, const String&, const Vector<bool>&)>;

Result<SceneInspectorGroupCommitObserver> MakePrefabOverrideCommit(SceneDraft* draft, Scene* scene,
                                                                   const Vector<GameObject::Ptr>& objects,
                                                                   const Vector<Component*>* components = nullptr);
} // namespace Ursa::Editor
