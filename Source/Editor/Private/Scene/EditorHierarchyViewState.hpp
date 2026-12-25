#pragma once

#include <Scene/Scene.hpp>
#include <utility>

namespace Ursa::Editor
{
class EditorHierarchyViewState final
{
public:
	bool SceneObjectVisible(ResourceId id) const;
	bool SceneObjectPickable(ResourceId id) const;
	void SetDefaultParent(ResourceId documentId, ResourceId objectId);
	void ClearDefaultParent();
	ResourceId DefaultParent(const Scene& scene, ResourceId documentId) const;
	void ToggleSceneObjectVisibility(Scene& scene, const GameObject::Ptr& object, bool onlyThisObject);
	void ToggleSceneObjectsVisibility(Scene& scene, const Vector<GameObject::Ptr>& objects,
	                                  bool onlyThisObject = false);
	void ToggleSceneObjectPickability(Scene& scene, const GameObject::Ptr& object, bool onlyThisObject);
	void ToggleSceneObjectsPickability(Scene& scene, const Vector<GameObject::Ptr>& objects,
	                                   bool onlyThisObject = false);
	Vector<ResourceId> SceneVisibilityExclusions(const Scene& scene) const;
	String SerializeSceneViewOverrides(const Scene& scene) const;
	Result<void> RestoreSceneViewOverrides(Scene& scene, const String& text);

	UInt64 SceneViewOverridesRevision() const
	{
		return sceneViewOverridesRevision;
	}

private:
	ResourceId defaultParent;
	ResourceId defaultParentDocument;
	Vector<std::pair<ResourceId, bool>> sceneVisibilityOverrides;
	Vector<std::pair<ResourceId, bool>> scenePickabilityOverrides;
	UInt64 sceneViewOverridesRevision = 0;
};
} // namespace Ursa::Editor
