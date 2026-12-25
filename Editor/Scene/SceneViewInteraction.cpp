#include <Scene/SceneViewInteraction.hpp>
#include <Scene/EditorHierarchy.hpp>
#include <Scene/SceneViewNavigation.hpp>
#include <Core/StringInterop.hpp>
#include <algorithm>
#include <cmath>
#include <exception>
#include <functional>
#include <limits>
#include <utility>

namespace Ursa::Editor
{
namespace
{
Vec4 Transform(const Mat4& matrix, Vec4 vector)
{
	const Float32 input[] = {vector.x, vector.y, vector.z, vector.w};
	Float32 output[4]{};
	for (Int32 row = 0; row < 4; ++row)
	{
		for (Int32 column = 0; column < 4; ++column)
		{
			output[row] += matrix.At(row, column) * input[column];
		}
	}
	return {output[0], output[1], output[2], output[3]};
}

Vec3 Add(Vec3 left, Vec3 right)
{
	return {left.x + right.x, left.y + right.y, left.z + right.z};
}

Vec3 Scale(Vec3 value, Float32 scalar)
{
	return {value.x * scalar, value.y * scalar, value.z * scalar};
}

bool IntersectBounds(Vec3 origin, Vec3 direction, const Bounds& bounds, Float32& distance)
{
	if (bounds.empty)
	{
		return false;
	}
	Float32 minimum = 0.f;
	Float32 maximum = std::numeric_limits<Float32>::max();
	const Float32 origins[] = {origin.x, origin.y, origin.z};
	const Float32 directions[] = {direction.x, direction.y, direction.z};
	const Float32 lower[] = {bounds.minimum.x, bounds.minimum.y, bounds.minimum.z};
	const Float32 upper[] = {bounds.maximum.x, bounds.maximum.y, bounds.maximum.z};
	for (Size axis = 0; axis < 3; ++axis)
	{
		if (std::abs(directions[axis]) < 1.0e-7f)
		{
			if (origins[axis] < lower[axis] || origins[axis] > upper[axis])
			{
				return false;
			}
			continue;
		}
		Float32 first = (lower[axis] - origins[axis]) / directions[axis];
		Float32 second = (upper[axis] - origins[axis]) / directions[axis];
		if (first > second)
		{
			std::swap(first, second);
		}
		minimum = std::max(minimum, first);
		maximum = std::min(maximum, second);
		if (minimum > maximum)
		{
			return false;
		}
	}
	distance = minimum;
	return maximum >= 0.f && std::isfinite(distance);
}

bool IntersectTriangle(Vec3 origin, Vec3 direction, Vec3 first, Vec3 second, Vec3 third, Float32& distance)
{
	const Vec3 edgeOne = second - first;
	const Vec3 edgeTwo = third - first;
	const Vec3 p = Cross(direction, edgeTwo);
	const Float32 determinant = Dot(edgeOne, p);
	if (!std::isfinite(determinant) || std::abs(determinant) < 1.0e-7f)
	{
		return false;
	}
	const Float32 inverse = 1.f / determinant;
	const Vec3 offset = origin - first;
	const Float32 u = Dot(offset, p) * inverse;
	if (u < 0.f || u > 1.f)
	{
		return false;
	}
	const Vec3 q = Cross(offset, edgeOne);
	const Float32 v = Dot(direction, q) * inverse;
	if (v < 0.f || u + v > 1.f)
	{
		return false;
	}
	distance = Dot(edgeTwo, q) * inverse;
	return std::isfinite(distance) && distance >= 0.f;
}

Vec3 TransformSceneVertex(const Mat4& world, Vec3 position)
{
	const Vec4 transformed = Transform(world, {position.x, position.y, position.z, 1.f});
	if (!std::isfinite(transformed.w) || std::abs(transformed.w) < 1.0e-7f)
	{
		return {std::numeric_limits<Float32>::quiet_NaN(), 0.f, 0.f};
	}
	return {transformed.x / transformed.w, transformed.y / transformed.w, transformed.z / transformed.w};
}
} // namespace

Result<SceneViewRay> CreateSceneViewRay(const Camera& camera, Float32 aspect, const ViewportLayout& layout,
                                        ViewportPoint screenPosition)
{
	const auto pixel = ScreenToViewportPixel(screenPosition, layout);
	if (!pixel || !layout.targetPixels.width || !layout.targetPixels.height || !std::isfinite(aspect) || aspect <= 0.f)
	{
		return Result<SceneViewRay>::Failure("The pointer is outside the Scene image viewport");
	}
	try
	{
		const Float32 x = 2.f * pixel->x / static_cast<Float32>(layout.targetPixels.width) - 1.f;
		const Float32 y = 1.f - 2.f * pixel->y / static_cast<Float32>(layout.targetPixels.height);
		const Mat4 inverse = camera.ViewProjection(aspect).Inverse();
		auto unproject = [&](Float32 depth) -> Result<Vec3>
		{
			const Vec4 homogeneous = Transform(inverse, {x, y, depth, 1.f});
			if (!std::isfinite(homogeneous.w) || std::abs(homogeneous.w) < 1.0e-7f)
			{
				return Result<Vec3>::Failure("The Scene camera ray has an invalid homogeneous coordinate");
			}
			return Result<Vec3>::Success(
			    {homogeneous.x / homogeneous.w, homogeneous.y / homogeneous.w, homogeneous.z / homogeneous.w});
		};
		auto nearPoint = unproject(0.f);
		auto farPoint = unproject(1.f);
		if (!nearPoint || !farPoint)
		{
			return Result<SceneViewRay>::Failure(!nearPoint ? nearPoint.error : farPoint.error);
		}
		const Vec3 direction = Normalized(farPoint.value - nearPoint.value);
		if (Dot(direction, direction) < 0.99f)
		{
			return Result<SceneViewRay>::Failure("The Scene camera ray is degenerate");
		}
		return Result<SceneViewRay>::Success({nearPoint.value, direction});
	}
	catch (const std::exception& error)
	{
		return Result<SceneViewRay>::Failure(ToUrsaString(error.what()));
	}
}

void FilterSceneViewRenderObjects(Vector<Rendering::RenderObject>& objects, const EditorHierarchy& hierarchy,
                                  bool requirePickable)
{
	objects.erase(std::remove_if(objects.begin(), objects.end(),
	                             [&](const Rendering::RenderObject& object)
	                             {
		                             return !hierarchy.SceneObjectVisible(object.objectId) ||
		                                    (requirePickable && !hierarchy.SceneObjectPickable(object.objectId));
	                             }),
	              objects.end());
}

Result<ResourceId> PickSceneObject(const Camera& camera, Float32 aspect, const ViewportLayout& layout,
                                   ViewportPoint screenPosition, const Vector<Rendering::RenderObject>& renderObjects,
                                   Scene& scene, const EditorHierarchy& hierarchy, Vector<ResourceId>* overlapping,
                                   Vec3* pickedPosition)
{
	auto ray = CreateSceneViewRay(camera, aspect, layout, screenPosition);
	if (!ray)
	{
		return Result<ResourceId>::Failure(ray.error);
	}
	Vector<std::pair<Float32, ResourceId>> candidates;
	for (const auto& object : renderObjects)
	{
		Float32 boundsDistance = 0.f;
		const bool boundsHit =
		    IntersectBounds(ray.value.origin, ray.value.direction, object.worldBounds, boundsDistance);
		Float32 objectDistance = std::numeric_limits<Float32>::max();
		if (object.meshSnapshot && object.jointPalette.empty() &&
		    object.subMesh < object.meshSnapshot->data.subMeshes.size())
		{
			const auto& data = object.meshSnapshot->data;
			const auto& subMesh = data.subMeshes[object.subMesh];
			const Size first = subMesh.firstIndex;
			if (first >= data.indices.size())
			{
				continue;
			}
			const Size end = first + std::min<Size>(data.indices.size() - first, subMesh.indexCount);
			for (Size index = first; index + 2 < end; index += 3)
			{
				const Int64 firstIndex = static_cast<Int64>(data.indices[index]) + subMesh.baseVertex;
				const Int64 secondIndex = static_cast<Int64>(data.indices[index + 1]) + subMesh.baseVertex;
				const Int64 thirdIndex = static_cast<Int64>(data.indices[index + 2]) + subMesh.baseVertex;
				if (firstIndex < 0 || secondIndex < 0 || thirdIndex < 0 ||
				    firstIndex >= static_cast<Int64>(data.positions.size()) ||
				    secondIndex >= static_cast<Int64>(data.positions.size()) ||
				    thirdIndex >= static_cast<Int64>(data.positions.size()))
				{
					continue;
				}
				const Vec3 firstVertex =
				    TransformSceneVertex(object.world, data.positions[static_cast<Size>(firstIndex)]);
				const Vec3 secondVertex =
				    TransformSceneVertex(object.world, data.positions[static_cast<Size>(secondIndex)]);
				const Vec3 thirdVertex =
				    TransformSceneVertex(object.world, data.positions[static_cast<Size>(thirdIndex)]);
				Float32 triangleDistance = 0.f;
				if (IntersectTriangle(ray.value.origin, ray.value.direction, firstVertex, secondVertex, thirdVertex,
				                      triangleDistance) &&
				    triangleDistance < objectDistance)
				{
					objectDistance = triangleDistance;
				}
			}
		}
		else if (boundsHit)
		{
			objectDistance = boundsDistance;
		}
		if (object.objectId && std::isfinite(objectDistance))
		{
			const auto existing = std::find_if(candidates.begin(), candidates.end(), [&](const auto& candidate)
			                                   { return candidate.second == object.objectId; });
			if (existing == candidates.end())
			{
				candidates.emplace_back(objectDistance, object.objectId);
			}
			else
			{
				existing->first = std::min(existing->first, objectDistance);
			}
		}
	}
	std::function<void(const GameObject::Ptr&)> considerTransform = [&](const GameObject::Ptr& object)
	{
		if (!object)
		{
			return;
		}
		auto active = scene.ActiveInHierarchy(object);
		if (!active || !active.value)
		{
			return;
		}
		auto id = scene.PersistentId(object);
		const bool hasRenderedBounds =
		    id && std::any_of(renderObjects.begin(), renderObjects.end(), [&](const auto& rendered)
		                      { return rendered.objectId == id.value && !rendered.worldBounds.empty; });
		if (id && hierarchy.SceneObjectVisible(id.value) && hierarchy.SceneObjectPickable(id.value) &&
		    !hasRenderedBounds)
		{
			auto world = scene.WorldTransform(object);
			if (world)
			{
				const Vec3 position{world.value.At(0, 3), world.value.At(1, 3), world.value.At(2, 3)};
				const Vec4 clip = Transform(camera.ViewProjection(aspect), {position.x, position.y, position.z, 1.f});
				if (std::isfinite(clip.w) && clip.w > 1.0e-7f && clip.z >= 0.f && clip.z <= clip.w)
				{
					const Float32 x = layout.displayRect.x + (clip.x / clip.w + 1.f) * layout.displayRect.width * 0.5f;
					const Float32 y = layout.displayRect.y + (1.f - clip.y / clip.w) * layout.displayRect.height * 0.5f;
					const Float32 deltaX = x - screenPosition.x;
					const Float32 deltaY = y - screenPosition.y;
					const Float32 distanceSquared = deltaX * deltaX + deltaY * deltaY;
					const Float32 rayDistance = Dot(position - ray.value.origin, ray.value.direction);
					if (distanceSquared <= 8.f * 8.f && rayDistance >= 0.f)
					{
						const auto existing =
						    std::find_if(candidates.begin(), candidates.end(),
						                 [&](const auto& candidate) { return candidate.second == id.value; });
						if (existing == candidates.end())
						{
							candidates.emplace_back(rayDistance, id.value);
						}
						else
						{
							existing->first = std::min(existing->first, rayDistance);
						}
					}
				}
			}
		}
		for (const auto& child : object->Children())
		{
			considerTransform(child);
		}
	};
	for (const auto& root : scene.RootGameObjects())
	{
		considerTransform(root);
	}
	std::stable_sort(candidates.begin(), candidates.end(),
	                 [](const auto& first, const auto& second) { return first.first < second.first; });
	if (overlapping)
	{
		overlapping->clear();
		overlapping->reserve(candidates.size());
		for (const auto& candidate : candidates)
		{
			overlapping->push_back(candidate.second);
		}
	}
	if (!candidates.empty())
	{
		if (pickedPosition)
		{
			const Float32 distance = candidates.front().first;
			*pickedPosition = {ray.value.origin.x + ray.value.direction.x * distance,
			                   ray.value.origin.y + ray.value.direction.y * distance,
			                   ray.value.origin.z + ray.value.direction.z * distance};
		}
		return Result<ResourceId>::Success(candidates.front().second);
	}
	return Result<ResourceId>::Failure("No scene object is under the pointer");
}

bool ProjectObjectOrigin(const Camera& camera, Float32 aspect, const ViewportLayout& layout, const Scene& scene,
                         const GameObject::Ptr& object, ViewportPoint& screen)
{
	if (!object || !std::isfinite(aspect) || aspect <= 0.f || !IsSceneViewCameraValid(camera))
	{
		return false;
	}
	auto world = scene.WorldTransform(object);
	if (!world)
	{
		return false;
	}
	const Vec4 clip = Transform(camera.ViewProjection(aspect),
	                            {world.value.At(0, 3), world.value.At(1, 3), world.value.At(2, 3), 1.f});
	if (!std::isfinite(clip.w) || clip.w <= 1.0e-7f || clip.z < 0.f || clip.z > clip.w)
	{
		return false;
	}
	screen = {layout.displayRect.x + (clip.x / clip.w + 1.f) * layout.displayRect.width * 0.5f,
	          layout.displayRect.y + (1.f - clip.y / clip.w) * layout.displayRect.height * 0.5f};
	return screen.x >= layout.displayRect.x && screen.x <= layout.displayRect.x + layout.displayRect.width &&
	       screen.y >= layout.displayRect.y && screen.y <= layout.displayRect.y + layout.displayRect.height;
}

bool SceneGizmoOccluded(Vec3 cameraPosition, Vec3 objectPosition, ResourceId objectId,
                        const Vector<Rendering::RenderObject>& occluders)
{
	const Float32 directionX = objectPosition.x - cameraPosition.x;
	const Float32 directionY = objectPosition.y - cameraPosition.y;
	const Float32 directionZ = objectPosition.z - cameraPosition.z;
	const Float32 distance = std::sqrt(directionX * directionX + directionY * directionY + directionZ * directionZ);
	const Float32 maximumDistance = distance - 0.03f;
	if (maximumDistance <= 0.f)
	{
		return false;
	}
	const Float32 direction[3]{directionX / distance, directionY / distance, directionZ / distance};
	const Float32 origin[3]{cameraPosition.x, cameraPosition.y, cameraPosition.z};
	for (const Rendering::RenderObject& candidate : occluders)
	{
		if (candidate.objectId == objectId || candidate.worldBounds.empty)
		{
			continue;
		}
		const Float32 minimum[3]{candidate.worldBounds.minimum.x, candidate.worldBounds.minimum.y,
		                         candidate.worldBounds.minimum.z};
		const Float32 maximum[3]{candidate.worldBounds.maximum.x, candidate.worldBounds.maximum.y,
		                         candidate.worldBounds.maximum.z};
		Float32 nearDistance = 0.f;
		Float32 farDistance = maximumDistance;
		bool intersects = true;
		for (Size axis = 0; axis < 3; ++axis)
		{
			if (std::abs(direction[axis]) < 1.0e-7f)
			{
				if (origin[axis] < minimum[axis] || origin[axis] > maximum[axis])
				{
					intersects = false;
					break;
				}
				continue;
			}
			Float32 first = (minimum[axis] - origin[axis]) / direction[axis];
			Float32 last = (maximum[axis] - origin[axis]) / direction[axis];
			if (first > last)
			{
				std::swap(first, last);
			}
			nearDistance = std::max(nearDistance, first);
			farDistance = std::min(farDistance, last);
			if (nearDistance > farDistance)
			{
				intersects = false;
				break;
			}
		}
		if (intersects && farDistance > 0.f && nearDistance < maximumDistance)
		{
			return true;
		}
	}
	return false;
}

bool ProjectSelectionBounds(const Mat4& viewProjection, const ViewportLayout& layout, const Bounds& bounds,
                            ViewportRect& projected)
{
	if (bounds.empty)
	{
		return false;
	}
	Float32 minimumX = std::numeric_limits<Float32>::max();
	Float32 minimumY = std::numeric_limits<Float32>::max();
	Float32 maximumX = std::numeric_limits<Float32>::lowest();
	Float32 maximumY = std::numeric_limits<Float32>::lowest();
	bool hasVisibleCorner = false;
	for (UInt32 corner = 0; corner < 8; ++corner)
	{
		const Vec4 clip = Transform(viewProjection, {(corner & 1) ? bounds.maximum.x : bounds.minimum.x,
		                                             (corner & 2) ? bounds.maximum.y : bounds.minimum.y,
		                                             (corner & 4) ? bounds.maximum.z : bounds.minimum.z, 1.f});
		if (!std::isfinite(clip.w) || clip.w <= 1.0e-7f || clip.z < 0.f || clip.z > clip.w)
		{
			continue;
		}
		const Float32 x = layout.displayRect.x + (clip.x / clip.w + 1.f) * layout.displayRect.width * 0.5f;
		const Float32 y = layout.displayRect.y + (1.f - clip.y / clip.w) * layout.displayRect.height * 0.5f;
		minimumX = std::min(minimumX, x);
		minimumY = std::min(minimumY, y);
		maximumX = std::max(maximumX, x);
		maximumY = std::max(maximumY, y);
		hasVisibleCorner = true;
	}
	if (!hasVisibleCorner)
	{
		return false;
	}
	projected = {minimumX, minimumY, maximumX - minimumX, maximumY - minimumY};
	return projected.x <= layout.displayRect.x + layout.displayRect.width &&
	       projected.y <= layout.displayRect.y + layout.displayRect.height &&
	       projected.x + projected.width >= layout.displayRect.x &&
	       projected.y + projected.height >= layout.displayRect.y;
}

bool ProjectSelectionBounds(const Camera& camera, Float32 aspect, const ViewportLayout& layout, const Bounds& bounds,
                            ViewportRect& projected)
{
	return std::isfinite(aspect) && aspect > 0.f &&
	       ProjectSelectionBounds(camera.ViewProjection(aspect), layout, bounds, projected);
}

bool ProjectScenePoint(const Mat4& viewProjection, const ViewportLayout& layout, Vec3 point, ViewportPoint& screen)
{
	const Vec4 clip = Transform(viewProjection, {point.x, point.y, point.z, 1.f});
	if (!std::isfinite(clip.w) || clip.w <= 1.0e-7f || clip.z < 0.f || clip.z > clip.w)
	{
		return false;
	}
	screen = {layout.displayRect.x + (clip.x / clip.w + 1.f) * layout.displayRect.width * 0.5f,
	          layout.displayRect.y + (1.f - clip.y / clip.w) * layout.displayRect.height * 0.5f};
	return std::isfinite(screen.x) && std::isfinite(screen.y);
}

Vector<ResourceId> PickSceneObjectsInRectangle(const Camera& camera, Float32 aspect, const ViewportLayout& layout,
                                               ViewportPoint first, ViewportPoint second,
                                               const Vector<Rendering::RenderObject>& renderObjects, Scene& scene,
                                               const EditorHierarchy& hierarchy)
{
	const Float32 left = std::min(first.x, second.x);
	const Float32 top = std::min(first.y, second.y);
	const Float32 right = std::max(first.x, second.x);
	const Float32 bottom = std::max(first.y, second.y);
	const bool crossing = second.x < first.x;
	Vector<ResourceId> picked;
	for (const auto& object : renderObjects)
	{
		ViewportRect boundsRect;
		if (!object.objectId || !ProjectSelectionBounds(camera, aspect, layout, object.worldBounds, boundsRect))
		{
			continue;
		}
		if (!hierarchy.SceneObjectVisible(object.objectId) || !hierarchy.SceneObjectPickable(object.objectId))
		{
			continue;
		}
		const bool selected = crossing ? boundsRect.x <= right && boundsRect.x + boundsRect.width >= left &&
		                                     boundsRect.y <= bottom && boundsRect.y + boundsRect.height >= top
		                               : boundsRect.x >= left && boundsRect.x + boundsRect.width <= right &&
		                                     boundsRect.y >= top && boundsRect.y + boundsRect.height <= bottom;
		if (!selected || std::find(picked.begin(), picked.end(), object.objectId) != picked.end())
		{
			continue;
		}
		picked.push_back(object.objectId);
	}
	std::function<void(const GameObject::Ptr&)> collectTransforms = [&](const GameObject::Ptr& object)
	{
		if (!object)
		{
			return;
		}
		auto active = scene.ActiveInHierarchy(object);
		if (!active || !active.value)
		{
			return;
		}
		auto id = scene.PersistentId(object);
		const bool hasRenderedBounds =
		    id && std::any_of(renderObjects.begin(), renderObjects.end(), [&](const auto& rendered)
		                      { return rendered.objectId == id.value && !rendered.worldBounds.empty; });
		if (id && hierarchy.SceneObjectVisible(id.value) && hierarchy.SceneObjectPickable(id.value) &&
		    !hasRenderedBounds)
		{
			ViewportPoint origin;
			if (ProjectObjectOrigin(camera, aspect, layout, scene, object, origin))
			{
				const bool inside = origin.x >= left && origin.x <= right && origin.y >= top && origin.y <= bottom;
				if (inside && std::find(picked.begin(), picked.end(), id.value) == picked.end())
				{
					picked.push_back(id.value);
				}
			}
		}
		for (const auto& child : object->Children())
		{
			collectTransforms(child);
		}
	};
	for (const auto& root : scene.RootGameObjects())
	{
		collectTransforms(root);
	}
	return picked;
}

Result<SceneDropPoint> ResolveSceneDropPoint(const Camera& camera, Float32 aspect, const ViewportLayout& layout,
                                             ViewportPoint screenPosition,
                                             const Vector<Rendering::RenderObject>& renderObjects)
{
	const auto pixel = ScreenToViewportPixel(screenPosition, layout);
	if (!pixel || !layout.targetPixels.width || !layout.targetPixels.height || !std::isfinite(aspect) || aspect <= 0.f)
	{
		return Result<SceneDropPoint>::Failure("The pointer is outside the Scene image viewport");
	}
	try
	{
		const Float32 x = 2.f * pixel->x / static_cast<Float32>(layout.targetPixels.width) - 1.f;
		const Float32 y = 1.f - 2.f * pixel->y / static_cast<Float32>(layout.targetPixels.height);
		const Mat4 inverse = camera.ViewProjection(aspect).Inverse();
		const auto unproject = [&](Float32 depth) -> Result<Vec3>
		{
			const Vec4 homogeneous = Transform(inverse, {x, y, depth, 1.f});
			if (!std::isfinite(homogeneous.w) || std::abs(homogeneous.w) < 1.0e-7f)
			{
				return Result<Vec3>::Failure("The Scene camera ray has an invalid homogeneous coordinate");
			}
			return Result<Vec3>::Success(
			    {homogeneous.x / homogeneous.w, homogeneous.y / homogeneous.w, homogeneous.z / homogeneous.w});
		};
		auto nearPoint = unproject(0.f);
		auto farPoint = unproject(1.f);
		if (!nearPoint || !farPoint)
		{
			return Result<SceneDropPoint>::Failure(!nearPoint ? nearPoint.error : farPoint.error);
		}
		const Vec3 direction = Normalized(farPoint.value - nearPoint.value);
		if (Dot(direction, direction) < 0.99f)
		{
			return Result<SceneDropPoint>::Failure("The Scene camera ray is degenerate");
		}
		Float32 nearest = std::numeric_limits<Float32>::max();
		bool hitGeometry = false;
		for (const auto& object : renderObjects)
		{
			Float32 distance = 0.f;
			if (IntersectBounds(nearPoint.value, direction, object.worldBounds, distance) && distance < nearest)
			{
				nearest = distance;
				hitGeometry = true;
			}
		}
		if (hitGeometry)
		{
			return Result<SceneDropPoint>::Success({Add(nearPoint.value, Scale(direction, nearest)), true});
		}
		const Vec3 planeNormal = Normalized(camera.target - camera.position);
		const Float32 denominator = Dot(direction, planeNormal);
		if (std::abs(denominator) < 1.0e-6f)
		{
			return Result<SceneDropPoint>::Failure("The Scene camera ray is parallel to the camera target plane");
		}
		const Float32 planeDistance = Dot(camera.target - nearPoint.value, planeNormal) / denominator;
		if (!std::isfinite(planeDistance) || planeDistance < 0.f)
		{
			return Result<SceneDropPoint>::Failure("The Scene camera target plane is behind the viewport ray");
		}
		return Result<SceneDropPoint>::Success({Add(nearPoint.value, Scale(direction, planeDistance)), false});
	}
	catch (const std::exception& error)
	{
		return Result<SceneDropPoint>::Failure(ToUrsaString(error.what()));
	}
}
} // namespace Ursa::Editor
