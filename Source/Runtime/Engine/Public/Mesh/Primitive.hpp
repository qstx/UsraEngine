#pragma once

#include <Scene/GameObject.hpp>

namespace Ursa
{
class Scene;
class ResourceSession;

enum class PrimitiveType : Int32
{
	Cube = 0,
	Sphere = 1,
	Capsule = 2,
	Cylinder = 3,
	Plane = 4,
	Quad = 5
};

ResourceId BuiltinCubeMeshId();

ResourceId BuiltinDefaultMaterialId();

Result<GameObject::Ptr> CreatePrimitive(Scene& scene, ResourceSession& resources, PrimitiveType type, String name = {});
} // namespace Ursa
