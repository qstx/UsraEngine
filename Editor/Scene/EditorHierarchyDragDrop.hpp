#pragma once

#include <Scene/Scene.hpp>
#include <Workspace/EditorSelectionContext.hpp>
#include <functional>
#include <utility>

namespace Ursa::Editor
{
struct EditorDragSession;

enum class HierarchyDropZone
{
	Above,
	Into,
	Below
};

HierarchyDropZone ClassifyHierarchyDropZone(float rowY, float rowTop, float rowBottom);

Result<Vector<EditorSelectionEntry>>
NormalizeHierarchyDragSources(const EditorDragSession& session, ResourceId documentId, bool playSession,
                              const std::function<ResourceId(ResourceId)>& parentOf);

std::pair<ResourceId, HierarchyDropZone>
ResolveHierarchyDropAtCursor(const Vector<EditorSelectionEntry>& visibleRows, ResourceId documentId, bool playSession,
                             const std::function<ResourceId(ResourceId)>& parentOf, const EditorDragSession& session,
                             ResourceId targetId, HierarchyDropZone zone, float cursorX, float contentStartX,
                             float indentWidth);

Result<void> SetSceneGameObjectWorldTransform(Scene& scene, const GameObject::Ptr& object, const Mat4& worldTransform);
Result<void> ApplyHierarchyDrop(Scene& scene, const EditorDragSession& session, ResourceId targetId,
                                HierarchyDropZone zone, ResourceId documentId);
Result<ResourceId> CreateEmptyParent(Scene& scene, const Vector<EditorSelectionEntry>& selection,
                                     ResourceId documentId);
} // namespace Ursa::Editor
