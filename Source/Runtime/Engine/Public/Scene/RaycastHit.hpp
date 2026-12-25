#pragma once

#include <Scene/Component.hpp>
#include <Math/Vec3.hpp>

namespace Ursa
{
struct RaycastHit
{
	ComponentId collider;
	ComponentId rigidbody;
	Vec3 point;
	Vec3 normal;
	Float32 distance = 0;
};
} // namespace Ursa
