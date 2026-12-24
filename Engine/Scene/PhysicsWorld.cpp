#include <Scene/PhysicsWorld.hpp>
#include <Scene/GameObject.hpp>
#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceTable.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterTable.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterTable.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <algorithm>
#include <cmath>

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
	JPH::PhysicsSystem system;
	Map<UInt32, Body> records;

	State()
	{
		layers.MapObjectToBroadPhaseLayer(staticLayer, JPH::BroadPhaseLayer(0));
		layers.MapObjectToBroadPhaseLayer(dynamicLayer, JPH::BroadPhaseLayer(1));
		pairs.EnableCollision(staticLayer, dynamicLayer);
		pairs.EnableCollision(dynamicLayer, dynamicLayer);
		filter = std::make_unique<JPH::ObjectVsBroadPhaseLayerFilterTable>(layers, 2, pairs, 2);
		system.Init(16384, 0, 32768, 16384, layers, *filter, pairs);
		system.SetGravity({0, -9.81f, 0});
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

	Result<void> Sync(ColliderComponent& collider, Vector<Writeback>& dynamic)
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
			found = records.emplace(id.index, Body{bodyId, id, rigidId, halfSize, mass, true}).first;
		}
		auto& entry = found->second;
		entry.seen = true;
		bodies.SetPositionAndRotationWhenChanged(entry.id, position, orientation, JPH::EActivation::DontActivate);
		if (rigidbody)
		{
			bodies.SetGravityFactor(entry.id, rigidbody->useGravity ? 1.f : 0.f);
			bodies.SetLinearVelocity(entry.id, ToJolt(rigidbody->LinearVelocity()));
			Size depth = 0;
			for (auto parent = object->Parent(); parent; parent = parent->Parent())
			{
				++depth;
			}
			dynamic.push_back({rigidbody, entry.id, depth});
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

Result<void> PhysicsWorld::Step(const Vector<ColliderComponent*>& colliders, Float32 seconds)
{
	for (auto& entry : state->records)
	{
		entry.second.seen = false;
	}
	Vector<Writeback> dynamic;
	for (auto* collider : colliders)
	{
		auto synced = state->Sync(*collider, dynamic);
		if (!synced)
		{
			return synced;
		}
	}
	for (auto it = state->records.begin(); it != state->records.end();)
	{
		if (!it->second.seen)
		{
			state->Remove(it->second.id);
			it = state->records.erase(it);
		}
		else
		{
			++it;
		}
	}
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
	return {};
}
} // namespace Ursa
