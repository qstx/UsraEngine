#include <Scene/PhysicsWorld.hpp>
#include <Scene/GameObject.hpp>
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
#include <tuple>

namespace Ursa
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

bool Finite(JPH::Vec3Arg v)
{
	return std::isfinite(v.GetX()) && std::isfinite(v.GetY()) && std::isfinite(v.GetZ());
}

Float32 AxisLength(const Mat4& world, int axis)
{
	const Vec3 column{world.At(0, axis), world.At(1, axis), world.At(2, axis)};
	return std::sqrt(Dot(column, column));
}

struct Body
{
	JPH::BodyID id;
	ComponentId collider;
	ComponentId rigidbody;
	Vec3 halfSize;
	Float32 mass;
	bool seen;
	bool trigger;
	UInt32 layer = 0;
};

struct ContactPair
{
	ComponentId first;
	ComponentId second;

	bool operator<(const ContactPair& other) const
	{
		return std::tie(first.index, first.generation, second.index, second.generation) <
		       std::tie(other.first.index, other.first.generation, other.second.index, other.second.generation);
	}
};

struct ContactSample
{
	ComponentId firstBody;
	ComponentId secondBody;
	Vec3 point;
	Vec3 normal;
	Vec3 velocity;
	bool trigger;
};

Vec3 Opposite(Vec3 v)
{
	return {-v.x, -v.y, -v.z};
}

// Jolt owns the body locks here. Only copy data, never run game code during the solve.
struct Contacts final : JPH::ContactListener
{
	explicit Contacts(const Map<UInt32, Body>& records) : records(records)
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

	void Finish(Vector<PhysicsContact>& events)
	{
		auto emit = [&](const ContactPair& pair, const ContactSample& sample, ContactPhase phase)
		{
			events.push_back({pair.first, pair.second, sample.secondBody, phase, sample.point, sample.normal,
			                  sample.velocity, sample.trigger});
			events.push_back({pair.second, pair.first, sample.firstBody, phase, sample.point, Opposite(sample.normal),
			                  Opposite(sample.velocity), sample.trigger});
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

	const Map<UInt32, Body>& records;
	Map<ContactPair, ContactSample> current;
	Map<ContactPair, ContactSample> previous;
};

struct RayLayerFilter final : JPH::BodyFilter
{
	RayLayerFilter(const Map<UInt32, Body>& bodies, LayerMask mask) : bodies(bodies), mask(mask)
	{
	}

	bool ShouldCollideLocked(const JPH::Body& body) const override
	{
		return mask.Contains(bodies.at(static_cast<UInt32>(body.GetUserData())).layer);
	}

	const Map<UInt32, Body>& bodies;
	LayerMask mask;
};

// Move sweeps against a snapshot. It neither advances other bodies nor pushes them.
struct CharacterFilter final : JPH::BodyFilter, JPH::CharacterContactListener
{
	explicit CharacterFilter(ComponentId own) : own(own)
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

	ComponentId own;
};

struct Writeback
{
	RigidbodyComponent* rigidbody;
	JPH::BodyID id;
	Size depth;
};

Result<void> ApplyPose(const Writeback& item, const JPH::BodyInterface& bodies)
{
	auto object = item.rigidbody->GetGameObject();
	auto local = object->GetLocalTransform().value;
	const auto p = bodies.GetPosition(item.id);
	const auto q = bodies.GetRotation(item.id);
	local.position = FromJolt(p);
	local.rotation = {q.GetX(), q.GetY(), q.GetZ(), q.GetW()};
	if (auto parent = object->Parent())
	{
		try
		{
			const Mat4 relative = parent->WorldTransform().value.InverseAffine() * Mat4::Translation(local.position);
			local.position = {relative.At(0, 3), relative.At(1, 3), relative.At(2, 3)};
			local.rotation = (parent->WorldRotation().value.Conjugate() * local.rotation).UnitRotation();
		}
		catch (const std::invalid_argument&)
		{
			return Result<void>::Failure("Cannot write a rigidbody pose under a singular parent transform");
		}
	}
	auto updated = object->SetLocalTransform(local);
	return updated ? item.rigidbody->SetLinearVelocity(FromJolt(bodies.GetLinearVelocity(item.id))) : updated;
}
} // namespace

struct PhysicsWorld::State
{
	JPH::BroadPhaseLayerInterfaceTable layers{2, 2};
	JPH::ObjectLayerPairFilterTable pairs{2};
	std::unique_ptr<JPH::ObjectVsBroadPhaseLayerFilterTable> filter;
	JPH::TempAllocatorMalloc scratch;
	JPH::JobSystemSingleThreaded jobs{JPH::cMaxPhysicsJobs};
	Map<UInt32, Body> records;
	Contacts contacts{records};
	JPH::PhysicsSystem system;

	State()
	{
		layers.MapObjectToBroadPhaseLayer(staticLayer, JPH::BroadPhaseLayer(0));
		layers.MapObjectToBroadPhaseLayer(dynamicLayer, JPH::BroadPhaseLayer(1));
		pairs.EnableCollision(staticLayer, dynamicLayer);
		pairs.EnableCollision(dynamicLayer, dynamicLayer);
		filter = std::make_unique<JPH::ObjectVsBroadPhaseLayerFilterTable>(layers, 2, pairs, 2);
		system.Init(16384, 0, 32768, 16384, layers, *filter, pairs);
		system.SetGravity({0, -9.81f, 0});
		system.SetContactListener(&contacts);
	}

	void Remove(JPH::BodyID id)
	{
		auto& bodies = system.GetBodyInterface();
		bodies.RemoveBody(id);
		bodies.DestroyBody(id);
	}

	~State()
	{
		for (const auto& entry : records)
		{
			Remove(entry.second.id);
		}
	}

	Result<void> Sync(ColliderComponent& collider, Vector<Writeback>* dynamic)
	{
		const auto object = collider.GetGameObject();
		auto* rigidbody = object->FindComponent<RigidbodyComponent>();
		if (rigidbody && !rigidbody->IsEnabled())
		{
			return {};
		}
		const auto world = object->WorldTransform().value;
		const auto rotation = object->WorldRotation().value;
		const JPH::Vec3 position(world.At(0, 3), world.At(1, 3), world.At(2, 3));
		const JPH::Quat orientation(rotation.x, rotation.y, rotation.z, rotation.w);
		const Vec3 scale{AxisLength(world, 0), AxisLength(world, 1), AxisLength(world, 2)};
		if (!Finite(ToJolt(scale)))
		{
			return Result<void>::Failure("Physics requires finite world scale");
		}
		if (scale.x == 0 || scale.y == 0 || scale.z == 0)
		{
			return {};
		}
		auto* box = dynamic_cast<BoxColliderComponent*>(&collider);
		Vec3 halfSize;
		if (box)
		{
			const auto size = box->Size();
			halfSize = {size.x * scale.x * 0.5f, size.y * scale.y * 0.5f, size.z * scale.z * 0.5f};
		}
		else if (auto* sphere = dynamic_cast<SphereColliderComponent*>(&collider))
		{
			const Float32 radius = sphere->Radius() * std::max({scale.x, scale.y, scale.z});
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
		const auto id = collider.Id();
		const auto rigidId = rigidbody ? rigidbody->Id() : ComponentId{};
		const auto mass = rigidbody ? rigidbody->Mass() : 0.f;
		// Slot reuse must never transfer the previous body's velocity or contacts.
		auto found = records.find(id.index);
		if (found != records.end())
		{
			const auto& old = found->second;
			if (old.collider != id || old.rigidbody != rigidId || old.mass != mass ||
			    old.trigger != collider.isTrigger || !ToJolt(old.halfSize).IsClose(ToJolt(halfSize), 1.0e-10f))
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
			if (box)
			{
				shape = new JPH::BoxShape(ToJolt(halfSize), std::min(0.02f, minimum * 0.5f));
			}
			else
			{
				shape = new JPH::SphereShape(halfSize.x);
			}
			JPH::BodyCreationSettings settings(shape, position, orientation,
			                                   rigidbody ? JPH::EMotionType::Dynamic : JPH::EMotionType::Static,
			                                   rigidbody ? dynamicLayer : staticLayer);
			settings.mUserData = id.index;
			settings.mIsSensor = collider.isTrigger;
			if (rigidbody)
			{
				settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
				settings.mMassPropertiesOverride.mMass = mass;
				settings.mLinearDamping = 0;
				// A removed or disabled supporting collider must immediately release resting bodies.
				settings.mAllowSleeping = false;
			}
			const auto bodyId = bodies.CreateAndAddBody(settings, rigidbody ? JPH::EActivation::Activate
			                                                                : JPH::EActivation::DontActivate);
			if (bodyId.IsInvalid())
			{
				return Result<void>::Failure("Scene physics body capacity exceeded");
			}
			found =
			    records.emplace(id.index, Body{bodyId, id, rigidId, halfSize, mass, true, collider.isTrigger}).first;
		}
		auto& entry = found->second;
		entry.seen = true;
		entry.layer = object->Layer().value;
		bodies.SetPositionAndRotationWhenChanged(entry.id, position, orientation, JPH::EActivation::DontActivate);
		if (rigidbody && dynamic)
		{
			bodies.SetGravityFactor(entry.id, rigidbody->useGravity ? 1.f : 0.f);
			bodies.SetLinearVelocity(entry.id, ToJolt(rigidbody->LinearVelocity()));
			Size depth = 0;
			for (auto parent = object->Parent(); parent; parent = parent->Parent())
			{
				++depth;
			}
			dynamic->push_back({rigidbody, entry.id, depth});
		}
		return {};
	}

	Result<void> Synchronize(const Vector<ColliderComponent*>& colliders, Vector<Writeback>* dynamic)
	{
		for (auto& entry : records)
		{
			entry.second.seen = false;
		}
		for (auto* collider : colliders)
		{
			auto synced = Sync(*collider, dynamic);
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
};

PhysicsWorld::PhysicsWorld()
{
	static JoltRuntime runtime;
	state = std::make_unique<State>();
}

PhysicsWorld::~PhysicsWorld() = default;

Result<UInt32> PhysicsWorld::MoveCharacter(const Vector<ColliderComponent*>& colliders,
                                           CharacterControllerComponent& controller, Vec3 displacement)
{
	auto synced = state->Synchronize(colliders, nullptr);
	if (!synced)
	{
		return Result<UInt32>::Failure(synced.error);
	}
	const auto owner = controller.GetGameObject();
	const auto transform = owner->WorldTransform().value;
	const JPH::Vec3 origin(transform.At(0, 3), transform.At(1, 3), transform.At(2, 3));
	if (!Finite(origin))
	{
		return Result<UInt32>::Failure("Invalid character position");
	}
	auto* own = owner->FindComponent<ColliderComponent>();
	CharacterFilter filter(own ? own->Id() : ComponentId{});
	const auto& config = controller.Settings();
	JPH::CharacterVirtualSettings settings;
	const auto half = config.height * 0.5f;
	settings.mShape = new JPH::CapsuleShape(half - config.radius, config.radius);
	settings.mShapeOffset = JPH::Vec3(0, half, 0);
	settings.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -config.radius);
	settings.mMaxSlopeAngle = JPH::DegreesToRadians(config.slopeLimit);
	settings.mMaxStrength = 0;
	settings.mCharacterPadding = std::min(0.01f, config.radius * 0.1f);
	JPH::CharacterVirtual character(&settings, origin, JPH::Quat::sIdentity(), &state->system);
	character.SetListener(&filter);
	character.RefreshContacts({}, {}, filter, {}, state->scratch);
	// One unit interval turns a world displacement into the exact requested sweep without integrating gravity.
	character.SetLinearVelocity(ToJolt(displacement));
	JPH::CharacterVirtual::ExtendedUpdateSettings step;
	step.mWalkStairsStepUp = JPH::Vec3(0, config.stepOffset, 0);
	step.mStickToFloorStepDown = -step.mWalkStairsStepUp;
	character.ExtendedUpdate(1.f, JPH::Vec3::sZero(), step, {}, {}, filter, {}, state->scratch);

	UInt32 flags = 0;
	for (const auto& contact : character.GetActiveContacts())
	{
		if (!contact.mHadCollision || contact.mWasDiscarded)
		{
			continue;
		}
		const float up = contact.mSurfaceNormal.GetY();
		if (up < -0.5f)
		{
			flags |= CharacterControllerComponent::above;
		}
		else if (character.IsSlopeTooSteep(contact.mSurfaceNormal))
		{
			flags |= CharacterControllerComponent::sides;
		}
	}
	if (character.GetGroundState() == JPH::CharacterBase::EGroundState::OnGround)
	{
		flags |= CharacterControllerComponent::below;
	}
	auto local = owner->GetLocalTransform().value;
	local.position = FromJolt(character.GetPosition());
	if (auto parent = owner->Parent())
	{
		try
		{
			const Mat4 relative = parent->WorldTransform().value.InverseAffine() * Mat4::Translation(local.position);
			local.position = {relative.At(0, 3), relative.At(1, 3), relative.At(2, 3)};
		}
		catch (const std::invalid_argument&)
		{
			return Result<UInt32>::Failure("Cannot move a character under a singular parent transform");
		}
	}
	auto result = owner->SetLocalTransform(local);
	return result ? Result<UInt32>::Success(flags) : Result<UInt32>::Failure(result.error);
}

Result<RaycastHit> PhysicsWorld::Raycast(const Vector<ColliderComponent*>& colliders, Vec3 origin, Vec3 direction,
                                         Float32 maxDistance, LayerMask mask)
{
	const auto start = ToJolt(origin);
	const auto axis = ToJolt(direction);
	if (!Finite(start) || !Finite(axis) || axis.LengthSq() <= 1.e-10f)
	{
		return {};
	}
	auto synced = state->Synchronize(colliders, nullptr);
	if (!synced)
	{
		return Result<RaycastHit>::Failure(synced.error);
	}
	if (state->records.empty())
	{
		return {};
	}

	// Jolt casts a finite segment. Bound even unbounded rays by the farthest corner of the scene.
	auto& system = state->system;
	const auto bounds = system.GetBounds();
	const auto farthest = JPH::Vec3::sMax((bounds.mMin - start).Abs(), (bounds.mMax - start).Abs());
	const auto length = std::min(maxDistance, farthest.Length() + 1.f);
	const JPH::RRayCast ray(start, axis.Normalized() * length);
	JPH::RayCastSettings settings;
	settings.mTreatConvexAsSolid = false;
	JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> collector;
	const RayLayerFilter filter(state->records, mask);
	system.GetNarrowPhaseQuery().CastRay(ray, settings, collector, {}, {}, filter);
	if (!collector.HadHit())
	{
		return {};
	}
	const auto& hit = collector.mHit;
	JPH::BodyLockRead lock(system.GetBodyLockInterface(), hit.mBodyID);
	if (!lock.Succeeded())
	{
		return {};
	}
	const auto& body = lock.GetBody();
	const auto& record = state->records.at(static_cast<UInt32>(body.GetUserData()));
	const auto point = ray.GetPointOnRay(hit.mFraction);
	const auto normal = body.GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, point);
	return Result<RaycastHit>::Success(
	    {record.collider, record.rigidbody, FromJolt(point), FromJolt(normal), length * hit.mFraction});
}

Result<void> PhysicsWorld::Step(const Vector<ColliderComponent*>& colliders, Float32 seconds,
                                Vector<PhysicsContact>& events)
{
	Vector<Writeback> dynamic;
	auto synced = state->Synchronize(colliders, &dynamic);
	if (!synced)
	{
		return synced;
	}
	state->contacts.current.clear();
	if (state->system.Update(seconds, 1, &state->scratch, &state->jobs) != JPH::EPhysicsUpdateError::None)
	{
		return Result<void>::Failure("Scene physics contact capacity exceeded");
	}
	// Convert world poses to local space only after each dynamic ancestor has its new pose.
	std::sort(dynamic.begin(), dynamic.end(), [](const Writeback& a, const Writeback& b) { return a.depth < b.depth; });
	for (const auto& item : dynamic)
	{
		auto applied = ApplyPose(item, state->system.GetBodyInterface());
		if (!applied)
		{
			return applied;
		}
	}
	state->contacts.Finish(events);
	return {};
}
} // namespace Ursa
