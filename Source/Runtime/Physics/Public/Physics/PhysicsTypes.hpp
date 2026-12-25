#pragma once

#include <Core/Types.hpp>
#include <Math/Quat.hpp>
#include <Math/Vec3.hpp>
#include <limits>

namespace Ursa
{
namespace Physics
{
struct PhysicsObjectId
{
	UInt32 index = (std::numeric_limits<UInt32>::max)();
	UInt32 generation = 0;

	explicit operator bool() const
	{
		return index != (std::numeric_limits<UInt32>::max)();
	}
};

inline bool operator==(PhysicsObjectId left, PhysicsObjectId right)
{
	return left.index == right.index && left.generation == right.generation;
}

inline bool operator!=(PhysicsObjectId left, PhysicsObjectId right)
{
	return !(left == right);
}

enum class ColliderShape : UInt8
{
	Unknown,
	Box,
	Sphere
};

// Scene-independent body description. Scale is already converted to world-space axis lengths.
struct ColliderState
{
	PhysicsObjectId collider;
	PhysicsObjectId rigidbody;
	ColliderShape shape = ColliderShape::Unknown;
	Vec3 position{};
	Quat rotation{};
	Vec3 scale{1, 1, 1};
	Vec3 boxSize{1, 1, 1};
	Float32 sphereRadius = 0.5f;
	Float32 mass = 0;
	UInt32 layer = 0;
	bool enabled = true;
	bool trigger = false;
	bool useGravity = true;
	Vec3 linearVelocity{};
};

struct CharacterMoveParameters
{
	PhysicsObjectId collider;
	Vec3 position{};
	Vec3 displacement{};
	Float32 height = 1.8f;
	Float32 radius = 0.4f;
	Float32 stepOffset = 0.3f;
	Float32 slopeLimit = 45.f;
};

struct CharacterMoveResult
{
	Vec3 position{};
	bool sides = false;
	bool above = false;
	bool below = false;
};

struct RaycastQuery
{
	Vec3 origin{};
	Vec3 direction{};
	Float32 maxDistance = 0;
	UInt32 layerMask = 0;
};

struct RaycastResult
{
	bool hit = false;
	PhysicsObjectId collider;
	PhysicsObjectId rigidbody;
	Vec3 point{};
	Vec3 normal{};
	Float32 distance = 0;
};

enum class ContactPhase : UInt32
{
	Enter,
	Stay,
	Exit
};

struct ContactEvent
{
	PhysicsObjectId self;
	PhysicsObjectId other;
	PhysicsObjectId otherRigidbody;
	ContactPhase phase = ContactPhase::Enter;
	Vec3 point{};
	Vec3 normal{};
	Vec3 relativeVelocity{};
	bool trigger = false;
};

struct BodyPose
{
	PhysicsObjectId collider;
	PhysicsObjectId rigidbody;
	Vec3 position{};
	Quat rotation{};
	Vec3 linearVelocity{};
};
} // namespace Physics
} // namespace Ursa
