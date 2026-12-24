#pragma once

#include <Scene/Component.hpp>
#include <Math/Vec3.hpp>

namespace Ursa
{
enum class ContactPhase : UInt32
{
	Enter,
	Stay,
	Exit
};

struct PhysicsContact
{
	ComponentId self;
	ComponentId other;
	ComponentId otherRigidbody;
	ContactPhase phase = ContactPhase::Enter;
	Vec3 point;
	Vec3 normal;
	Vec3 relativeVelocity;
	bool trigger = false;
};
} // namespace Ursa
