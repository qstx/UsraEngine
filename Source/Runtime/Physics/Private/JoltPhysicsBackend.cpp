#include <Physics/PhysicsBackend.hpp>

#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceTable.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterTable.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterTable.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <tuple>
#include <utility>

namespace Ursa
{
namespace Physics
{
namespace
{
struct JoltRuntime
{
	JoltRuntime()
	{
		JPH::RegisterDefaultAllocator();
		JPH::Factory::sInstance = new JPH::Factory();
		JPH::RegisterTypes();
	}

	~JoltRuntime()
	{
		JPH::UnregisterTypes();
		delete JPH::Factory::sInstance;
		JPH::Factory::sInstance = nullptr;
	}
};

constexpr JPH::ObjectLayer staticLayer = 0;
constexpr JPH::ObjectLayer dynamicLayer = 1;

JPH::Vec3 ToJolt(Vec3 value)
{
	return {value.x, value.y, value.z};
}

Vec3 FromJolt(JPH::Vec3Arg value)
{
	return {value.GetX(), value.GetY(), value.GetZ()};
}

bool Finite(JPH::Vec3Arg value)
{
	return std::isfinite(value.GetX()) && std::isfinite(value.GetY()) && std::isfinite(value.GetZ());
}

bool LayerInMask(UInt32 layerMask, UInt32 layer)
{
	return layer < 32 && (layerMask & (UInt32{1} << layer)) != 0;
}

struct BodyRecord
{
	JPH::BodyID id;
	PhysicsObjectId collider;
	PhysicsObjectId rigidbody;
	Vec3 halfSize;
	Float32 mass;
	bool seen;
	bool trigger;
	UInt32 layer = 0;
};

struct ContactPair
{
	PhysicsObjectId first;
	PhysicsObjectId second;

	bool operator<(const ContactPair& other) const
	{
		return std::tie(first.index, first.generation, second.index, second.generation) <
		       std::tie(other.first.index, other.first.generation, other.second.index, other.second.generation);
	}
};

struct ContactSample
{
	PhysicsObjectId firstBody;
	PhysicsObjectId secondBody;
	Vec3 point;
	Vec3 normal;
	Vec3 velocity;
	bool trigger;
};

Vec3 Opposite(Vec3 value)
{
	return {-value.x, -value.y, -value.z};
}

// Jolt owns the body locks here. Only copy data, never run game code during the solve.
struct Contacts final : JPH::ContactListener
{
	explicit Contacts(const Map<UInt32, BodyRecord>& records) : records(records)
	{
	}

	void OnContactAdded(const JPH::Body& a, const JPH::Body& b, const JPH::ContactManifold& manifold,
	                    JPH::ContactSettings&) override
	{
		Collect(a, b, manifold);
	}

	void OnContactPersisted(const JPH::Body& a, const JPH::Body& b, const JPH::ContactManifold& manifold,
	                        JPH::ContactSettings&) override
	{
		Collect(a, b, manifold);
	}

	void Collect(const JPH::Body& a, const JPH::Body& b, const JPH::ContactManifold& manifold)
	{
		if (manifold.mPenetrationDepth < 0)
		{
			return;
		}
		const auto& left = records.at(static_cast<UInt32>(a.GetUserData()));
		const auto& right = records.at(static_cast<UInt32>(b.GetUserData()));
		const bool flip = left.collider.index > right.collider.index;
		const auto& first = flip ? right : left;
		const auto& second = flip ? left : right;
		const auto point = (manifold.GetWorldSpaceContactPointOn1(0) + manifold.GetWorldSpaceContactPointOn2(0)) * 0.5f;
		const auto velocity = a.GetLinearVelocity() - b.GetLinearVelocity();
		current[{first.collider, second.collider}] = {
		    first.rigidbody,
		    second.rigidbody,
		    FromJolt(point),
		    FromJolt(flip ? manifold.mWorldSpaceNormal : -manifold.mWorldSpaceNormal),
		    FromJolt(flip ? -velocity : velocity),
		    left.trigger || right.trigger};
	}

	void Finish(Vector<ContactEvent>& events)
	{
		auto emit = [&](const ContactPair& pair, const ContactSample& sample, ContactPhase phase)
		{
			ContactEvent first;
			first.self = pair.first;
			first.other = pair.second;
			first.otherRigidbody = sample.secondBody;
			first.phase = phase;
			first.point = sample.point;
			first.normal = sample.normal;
			first.relativeVelocity = sample.velocity;
			first.trigger = sample.trigger;
			events.push_back(first);

			ContactEvent second;
			second.self = pair.second;
			second.other = pair.first;
			second.otherRigidbody = sample.firstBody;
			second.phase = phase;
			second.point = sample.point;
			second.normal = Opposite(sample.normal);
			second.relativeVelocity = Opposite(sample.velocity);
			second.trigger = sample.trigger;
			events.push_back(second);
		};
		// Slot generations distinguish a replacement from a persistent contact. Always exit old pairs first.
		for (const auto& entry : previous)
		{
			const auto now = current.find(entry.first);
			if (now == current.end() || now->second.trigger != entry.second.trigger)
			{
				emit(entry.first, entry.second, ContactPhase::Exit);
			}
		}
		for (const auto& entry : current)
		{
			const auto old = previous.find(entry.first);
			const auto phase = old == previous.end() || old->second.trigger != entry.second.trigger
			                       ? ContactPhase::Enter
			                       : ContactPhase::Stay;
			emit(entry.first, entry.second, phase);
		}
		previous.swap(current);
	}

	const Map<UInt32, BodyRecord>& records;
	Map<ContactPair, ContactSample> current;
	Map<ContactPair, ContactSample> previous;
};

struct RayLayerFilter final : JPH::BodyFilter
{
	RayLayerFilter(const Map<UInt32, BodyRecord>& bodies, UInt32 layerMask) : bodies(bodies), layerMask(layerMask)
	{
	}

	bool ShouldCollideLocked(const JPH::Body& body) const override
	{
		return LayerInMask(layerMask, bodies.at(static_cast<UInt32>(body.GetUserData())).layer);
	}

	const Map<UInt32, BodyRecord>& bodies;
	UInt32 layerMask;
};

// Move sweeps against a snapshot. It neither advances other bodies nor pushes them.
struct CharacterFilter final : JPH::BodyFilter, JPH::CharacterContactListener
{
	explicit CharacterFilter(PhysicsObjectId own) : own(own)
	{
	}

	bool ShouldCollideLocked(const JPH::Body& body) const override
	{
		return !body.IsSensor() && body.GetUserData() != own.index;
	}

	void OnAdjustBodyVelocity(const JPH::CharacterVirtual*, const JPH::Body&, JPH::Vec3& linear,
	                          JPH::Vec3& angular) override
	{
		linear = angular = JPH::Vec3::sZero();
	}

	PhysicsObjectId own;
};

class JoltPhysicsBackend final : public PhysicsBackend
{
public:
	JoltPhysicsBackend()
	{
		layers.MapObjectToBroadPhaseLayer(staticLayer, JPH::BroadPhaseLayer(0));
		layers.MapObjectToBroadPhaseLayer(dynamicLayer, JPH::BroadPhaseLayer(1));
		pairs.EnableCollision(staticLayer, dynamicLayer);
		pairs.EnableCollision(dynamicLayer, dynamicLayer);
		broadPhaseFilter = std::make_unique<JPH::ObjectVsBroadPhaseLayerFilterTable>(layers, 2, pairs, 2);
		system.Init(16384, 0, 32768, 16384, layers, *broadPhaseFilter, pairs);
		system.SetGravity({0, -9.81f, 0});
		system.SetContactListener(&contacts);
	}

	~JoltPhysicsBackend() override
	{
		for (const auto& entry : records)
		{
			Remove(entry.second.id);
		}
	}

	Result<void> Synchronize(const Vector<ColliderState>& colliders, bool captureDynamics) override
	{
		for (auto& entry : records)
		{
			entry.second.seen = false;
		}
		dynamicOrder.clear();
		for (const auto& collider : colliders)
		{
			auto synced = Sync(collider, captureDynamics);
			if (!synced)
			{
				return synced;
			}
		}
		for (auto it = records.begin(); it != records.end();)
		{
			if (!it->second.seen)
			{
				Remove(it->second.id);
				it = records.erase(it);
			}
			else
			{
				++it;
			}
		}
		return {};
	}

private:
	void Remove(JPH::BodyID id)
	{
		auto& bodies = system.GetBodyInterface();
		bodies.RemoveBody(id);
		bodies.DestroyBody(id);
	}

	Result<void> Sync(const ColliderState& collider, bool captureDynamics)
	{
		if (!collider.enabled)
		{
			return {};
		}
		const JPH::Vec3 position = ToJolt(collider.position);
		const JPH::Quat orientation(collider.rotation.x, collider.rotation.y, collider.rotation.z, collider.rotation.w);
		const JPH::Vec3 scale = ToJolt(collider.scale);
		if (!Finite(scale))
		{
			return Result<void>::Failure("Physics requires finite world scale");
		}
		if (collider.scale.x == 0 || collider.scale.y == 0 || collider.scale.z == 0)
		{
			return {};
		}
		Vec3 halfSize;
		if (collider.shape == ColliderShape::Box)
		{
			const Vec3 size = collider.boxSize;
			halfSize = {size.x * collider.scale.x * 0.5f, size.y * collider.scale.y * 0.5f,
			            size.z * collider.scale.z * 0.5f};
		}
		else if (collider.shape == ColliderShape::Sphere)
		{
			const Float32 radius =
			    collider.sphereRadius * std::max({collider.scale.x, collider.scale.y, collider.scale.z});
			halfSize = {radius, radius, radius};
		}
		else
		{
			return Result<void>::Failure("Unknown collider shape");
		}
		if (!Finite(position) || !orientation.IsNormalized() || !Finite(ToJolt(halfSize)))
		{
			return Result<void>::Failure("Physics requires finite transforms and dimensions");
		}
		const auto minimum = std::min({halfSize.x, halfSize.y, halfSize.z});
		if (minimum <= 0)
		{
			return {};
		}
		const auto id = collider.collider;
		const auto rigidId = collider.rigidbody;
		const bool dynamicBody = static_cast<bool>(rigidId);
		const auto mass = dynamicBody ? collider.mass : 0.f;
		// Slot reuse must never transfer the previous body's velocity or contacts.
		auto found = records.find(id.index);
		if (found != records.end())
		{
			const auto& old = found->second;
			if (old.collider != id || old.rigidbody != rigidId || old.mass != mass || old.trigger != collider.trigger ||
			    !ToJolt(old.halfSize).IsClose(ToJolt(halfSize), 1.0e-10f))
			{
				Remove(old.id);
				records.erase(found);
				found = records.end();
			}
		}
		auto& bodies = system.GetBodyInterface();
		if (found == records.end())
		{
			JPH::RefConst<JPH::Shape> shape;
			if (collider.shape == ColliderShape::Box)
			{
				shape = new JPH::BoxShape(ToJolt(halfSize), std::min(0.02f, minimum * 0.5f));
			}
			else
			{
				shape = new JPH::SphereShape(halfSize.x);
			}
			JPH::BodyCreationSettings settings(shape, position, orientation,
			                                   dynamicBody ? JPH::EMotionType::Dynamic : JPH::EMotionType::Static,
			                                   dynamicBody ? dynamicLayer : staticLayer);
			settings.mUserData = id.index;
			settings.mIsSensor = collider.trigger;
			if (dynamicBody)
			{
				settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
				settings.mMassPropertiesOverride.mMass = mass;
				settings.mLinearDamping = 0;
				// A removed or disabled supporting collider must immediately release resting bodies.
				settings.mAllowSleeping = false;
			}
			const auto bodyId = bodies.CreateAndAddBody(settings, dynamicBody ? JPH::EActivation::Activate
			                                                                  : JPH::EActivation::DontActivate);
			if (bodyId.IsInvalid())
			{
				return Result<void>::Failure("Scene physics body capacity exceeded");
			}
			found = records
			            .emplace(id.index, BodyRecord{bodyId, id, rigidId, halfSize, mass, true, collider.trigger,
			                                          collider.layer})
			            .first;
		}
		auto& entry = found->second;
		entry.seen = true;
		entry.layer = collider.layer;
		bodies.SetPositionAndRotationWhenChanged(entry.id, position, orientation, JPH::EActivation::DontActivate);
		if (dynamicBody && captureDynamics)
		{
			bodies.SetGravityFactor(entry.id, collider.useGravity ? 1.f : 0.f);
			bodies.SetLinearVelocity(entry.id, ToJolt(collider.linearVelocity));
			dynamicOrder.push_back(id.index);
		}
		return {};
	}

	JPH::BroadPhaseLayerInterfaceTable layers{2, 2};
	JPH::ObjectLayerPairFilterTable pairs{2};
	std::unique_ptr<JPH::ObjectVsBroadPhaseLayerFilterTable> broadPhaseFilter;
	JPH::TempAllocatorMalloc scratch;
	JPH::JobSystemSingleThreaded jobs{JPH::cMaxPhysicsJobs};
	Map<UInt32, BodyRecord> records;
	Contacts contacts{records};
	JPH::PhysicsSystem system;
	Vector<UInt32> dynamicOrder;

public:
	Result<CharacterMoveResult> MoveCharacter(const CharacterMoveParameters& parameters) override
	{
		const JPH::Vec3 origin = ToJolt(parameters.position);
		if (!Finite(origin))
		{
			return Result<CharacterMoveResult>::Failure("Invalid character position");
		}
		CharacterFilter filter(parameters.collider);
		JPH::CharacterVirtualSettings settings;
		const auto half = parameters.height * 0.5f;
		settings.mShape = new JPH::CapsuleShape(half - parameters.radius, parameters.radius);
		settings.mShapeOffset = JPH::Vec3(0, half, 0);
		settings.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -parameters.radius);
		settings.mMaxSlopeAngle = JPH::DegreesToRadians(parameters.slopeLimit);
		settings.mMaxStrength = 0;
		settings.mCharacterPadding = std::min(0.01f, parameters.radius * 0.1f);
		JPH::CharacterVirtual character(&settings, origin, JPH::Quat::sIdentity(), &system);
		character.SetListener(&filter);
		character.RefreshContacts({}, {}, filter, {}, scratch);
		// One unit interval turns a world displacement into the exact requested sweep without integrating gravity.
		character.SetLinearVelocity(ToJolt(parameters.displacement));
		JPH::CharacterVirtual::ExtendedUpdateSettings step;
		step.mWalkStairsStepUp = JPH::Vec3(0, parameters.stepOffset, 0);
		step.mStickToFloorStepDown = -step.mWalkStairsStepUp;
		character.ExtendedUpdate(1.f, JPH::Vec3::sZero(), step, {}, {}, filter, {}, scratch);

		CharacterMoveResult result;
		for (const auto& contact : character.GetActiveContacts())
		{
			if (!contact.mHadCollision || contact.mWasDiscarded)
			{
				continue;
			}
			const float up = contact.mSurfaceNormal.GetY();
			if (up < -0.5f)
			{
				result.above = true;
			}
			else if (character.IsSlopeTooSteep(contact.mSurfaceNormal))
			{
				result.sides = true;
			}
		}
		result.below = character.GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
		result.position = FromJolt(character.GetPosition());
		return Result<CharacterMoveResult>::Success(result);
	}

	Result<RaycastResult> Raycast(const RaycastQuery& query) override
	{
		const auto start = ToJolt(query.origin);
		const auto axis = ToJolt(query.direction);
		if (!Finite(start) || !Finite(axis) || axis.LengthSq() <= 1.e-10f)
		{
			return Result<RaycastResult>::Success({});
		}
		if (records.empty())
		{
			return Result<RaycastResult>::Success({});
		}

		// Jolt casts a finite segment. Bound even unbounded rays by the farthest corner of the scene.
		const auto bounds = system.GetBounds();
		const auto farthest = JPH::Vec3::sMax((bounds.mMin - start).Abs(), (bounds.mMax - start).Abs());
		const auto length = std::min(query.maxDistance, farthest.Length() + 1.f);
		const JPH::RRayCast ray(start, axis.Normalized() * length);
		JPH::RayCastSettings settings;
		settings.mTreatConvexAsSolid = false;
		JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> collector;
		const RayLayerFilter filter(records, query.layerMask);
		system.GetNarrowPhaseQuery().CastRay(ray, settings, collector, {}, {}, filter);
		if (!collector.HadHit())
		{
			return Result<RaycastResult>::Success({});
		}
		const auto& hit = collector.mHit;
		JPH::BodyLockRead lock(system.GetBodyLockInterface(), hit.mBodyID);
		if (!lock.Succeeded())
		{
			return Result<RaycastResult>::Success({});
		}
		const auto& body = lock.GetBody();
		const auto& record = records.at(static_cast<UInt32>(body.GetUserData()));
		const auto point = ray.GetPointOnRay(hit.mFraction);
		const auto normal = body.GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, point);
		RaycastResult result;
		result.hit = true;
		result.collider = record.collider;
		result.rigidbody = record.rigidbody;
		result.point = FromJolt(point);
		result.normal = FromJolt(normal);
		result.distance = length * hit.mFraction;
		return Result<RaycastResult>::Success(result);
	}

	Result<Vector<BodyPose>> Step(Float32 seconds) override
	{
		contacts.current.clear();
		if (system.Update(seconds, 1, &scratch, &jobs) != JPH::EPhysicsUpdateError::None)
		{
			return Result<Vector<BodyPose>>::Failure("Scene physics contact capacity exceeded");
		}
		Vector<BodyPose> poses;
		poses.reserve(dynamicOrder.size());
		auto& bodies = system.GetBodyInterface();
		for (UInt32 key : dynamicOrder)
		{
			const auto found = records.find(key);
			if (found == records.end())
			{
				continue;
			}
			const auto& record = found->second;
			const auto q = bodies.GetRotation(record.id);
			BodyPose pose;
			pose.collider = record.collider;
			pose.rigidbody = record.rigidbody;
			pose.position = FromJolt(bodies.GetPosition(record.id));
			pose.rotation = {q.GetX(), q.GetY(), q.GetZ(), q.GetW()};
			pose.linearVelocity = FromJolt(bodies.GetLinearVelocity(record.id));
			poses.push_back(pose);
		}
		return Result<Vector<BodyPose>>::Success(std::move(poses));
	}

	void FinishContacts(Vector<ContactEvent>& events) override
	{
		contacts.Finish(events);
	}
};

} // namespace

std::unique_ptr<PhysicsBackend> CreatePhysicsBackend()
{
	static JoltRuntime runtime;
	(void)runtime;
	return std::make_unique<JoltPhysicsBackend>();
}
} // namespace Physics
} // namespace Ursa
