#pragma once

#include <Core/Result.hpp>
#include <Math/Camera.hpp>
#include <Rendering/Scene/RenderObject.hpp>
#include <Scene/ViewportLayout.hpp>
#include <memory>

namespace Ursa
{
class GameObject;
class Scene;
} // namespace Ursa

namespace Ursa::Editor
{
class EditorHierarchy;

struct SceneDropPoint
{
	Vec3 world;
	bool hitGeometry = false;
};

struct SceneViewRay
{
	Vec3 origin;
	Vec3 direction;
};

Result<SceneViewRay> CreateSceneViewRay(const Camera& camera, Float32 aspect, const ViewportLayout& layout,
                                        ViewportPoint screenPosition);

void FilterSceneViewRenderObjects(Vector<Rendering::RenderObject>& objects, const EditorHierarchy& hierarchy,
                                  bool requirePickable);
Result<ResourceId> PickSceneObject(const Camera& camera, Float32 aspect, const ViewportLayout& layout,
                                   ViewportPoint screenPosition, const Vector<Rendering::RenderObject>& renderObjects,
                                   Scene& scene, const EditorHierarchy& hierarchy,
                                   Vector<ResourceId>* overlapping = nullptr, Vec3* pickedPosition = nullptr);
Vector<ResourceId> PickSceneObjectsInRectangle(const Camera& camera, Float32 aspect, const ViewportLayout& layout,
                                               ViewportPoint first, ViewportPoint second,
                                               const Vector<Rendering::RenderObject>& renderObjects, Scene& scene,
                                               const EditorHierarchy& hierarchy);

bool ProjectObjectOrigin(const Camera& camera, Float32 aspect, const ViewportLayout& layout, const Scene& scene,
                         const std::shared_ptr<GameObject>& object, ViewportPoint& screen);
bool SceneGizmoOccluded(Vec3 cameraPosition, Vec3 objectPosition, ResourceId objectId,
                        const Vector<Rendering::RenderObject>& occluders);
bool ProjectSelectionBounds(const Mat4& viewProjection, const ViewportLayout& layout, const Bounds& bounds,
                            ViewportRect& projected);
bool ProjectSelectionBounds(const Camera& camera, Float32 aspect, const ViewportLayout& layout, const Bounds& bounds,
                            ViewportRect& projected);
bool ProjectScenePoint(const Mat4& viewProjection, const ViewportLayout& layout, Vec3 point, ViewportPoint& screen);

Result<SceneDropPoint> ResolveSceneDropPoint(const Camera& camera, Float32 aspect, const ViewportLayout& layout,
                                             ViewportPoint screenPosition,
                                             const Vector<Rendering::RenderObject>& renderObjects);
} // namespace Ursa::Editor
