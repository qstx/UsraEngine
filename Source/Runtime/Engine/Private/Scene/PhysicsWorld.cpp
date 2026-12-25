#include <Scene/PhysicsWorld.hpp>
#include <Scene/GameObject.hpp>
#include <Physics/PhysicsBackend.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace Ursa
{
namespace
{
bool Finite(Vec3 value)
{
	return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

Float32 AxisLength(const Mat4& world, int axis)
{
	const Vec3 column{world.At(0, axis), world.At(1, axis), world.At(2, axis)};
	return std::sqrt(Dot(column, column));
}

Physics::PhysicsObjectId ToPhysicsId(ComponentId id)
{
	return {id.index, id.generation};
}

ComponentId ToComponentId(Physics::PhysicsObjectId id)
{
	return {id.index, id.generation};
}

ContactPhase ToContactPhase(Physics::ContactPhase phase)
{
	switch (phase)
	{
		case Physics::ContactPhase::Enter:
			return ContactPhase::Enter;
		case Physics::ContactPhase::Stay:
			return ContactPhase::Stay;
		case Physics::ContactPhase::Exit:
			return ContactPhase::Exit;
	}
	return ContactPhase::Enter;
}

struct Writeback
{
	RigidbodyComponent* rigidbody;
	Physics::BodyPose pose;
	Size depth;
};

Result<void> ApplyPose(const Writeback& item)
{
	auto object = item.rigidbody->GetGameObject();
	auto local = object->GetLocalTransform().value;
	local.position = item.pose.position;
	local.rotation = item.pose.rotation;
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
	return updated ? item.rigidbody->SetLinearVelocity(item.pose.linearVelocity) : updated;
}
} // namespace

struct PhysicsWorld::State
{
	struct DynamicBinding
	{
		RigidbodyComponent* rigidbody;
		ComponentId id;
		Size depth;
	};

	std::unique_ptr<Physics::PhysicsBackend> backend = Physics::CreatePhysicsBackend();
	Map<UInt32, DynamicBinding> dynamics;

	Result<void> Synchronize(const Vector<ColliderComponent*>& colliders, bool captureDynamics)
	{
		dynamics.clear();
		Vector<Physics::ColliderState> states;
		states.reserve(colliders.size());
		for (auto* collider : colliders)
		{
			Physics::ColliderState input;
			input.collider = ToPhysicsId(collider->Id());
			input.trigger = collider->isTrigger;
			const auto object = collider->GetGameObject();
			auto* rigidbody = object->FindComponent<RigidbodyComponent>();
			if (rigidbody && !rigidbody->IsEnabled())
			{
				input.enabled = false;
				states.push_back(input);
				continue;
			}
			const auto world = object->WorldTransform().value;
			const auto rotation = object->WorldRotation().value;
			input.position = {world.At(0, 3), world.At(1, 3), world.At(2, 3)};
			input.rotation = rotation;
			input.scale = {AxisLength(world, 0), AxisLength(world, 1), AxisLength(world, 2)};
			input.layer = object->Layer().value;
			if (rigidbody)
			{
				input.rigidbody = ToPhysicsId(rigidbody->Id());
				input.mass = rigidbody->Mass();
				input.useGravity = rigidbody->useGravity;
				input.linearVelocity = rigidbody->LinearVelocity();
				if (captureDynamics)
				{
					Size depth = 0;
					for (auto parent = object->Parent(); parent; parent = parent->Parent())
					{
						++depth;
					}
					dynamics[rigidbody->Id().index] = {rigidbody, rigidbody->Id(), depth};
				}
			}
			if (auto* box = dynamic_cast<BoxColliderComponent*>(collider))
			{
				input.shape = Physics::ColliderShape::Box;
				input.boxSize = box->Size();
			}
			else if (auto* sphere = dynamic_cast<SphereColliderComponent*>(collider))
			{
				input.shape = Physics::ColliderShape::Sphere;
				input.sphereRadius = sphere->Radius();
			}
			states.push_back(input);
		}
		return backend->Synchronize(states, captureDynamics);
	}
};

PhysicsWorld::PhysicsWorld()
{
	state = std::make_unique<State>();
}

PhysicsWorld::~PhysicsWorld() = default;

Result<UInt32> PhysicsWorld::MoveCharacter(const Vector<ColliderComponent*>& colliders,
                                           CharacterControllerComponent& controller, Vec3 displacement)
{
	auto synced = state->Synchronize(colliders, false);
	if (!synced)
	{
		return Result<UInt32>::Failure(synced.error);
	}
	const auto owner = controller.GetGameObject();
	const auto transform = owner->WorldTransform().value;
	const Vec3 origin{transform.At(0, 3), transform.At(1, 3), transform.At(2, 3)};
	const auto& config = controller.Settings();
	Physics::CharacterMoveParameters parameters;
	parameters.position = origin;
	parameters.displacement = displacement;
	parameters.height = config.height;
	parameters.radius = config.radius;
	parameters.stepOffset = config.stepOffset;
	parameters.slopeLimit = config.slopeLimit;
	if (auto* own = owner->FindComponent<ColliderComponent>())
	{
		parameters.collider = ToPhysicsId(own->Id());
	}
	auto moved = state->backend->MoveCharacter(parameters);
	if (!moved)
	{
		return Result<UInt32>::Failure(moved.error);
	}
	auto local = owner->GetLocalTransform().value;
	local.position = moved.value.position;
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
	UInt32 flags = 0;
	if (moved.value.above)
	{
		flags |= CharacterControllerComponent::above;
	}
	if (moved.value.sides)
	{
		flags |= CharacterControllerComponent::sides;
	}
	if (moved.value.below)
	{
		flags |= CharacterControllerComponent::below;
	}
	auto result = owner->SetLocalTransform(local);
	return result ? Result<UInt32>::Success(flags) : Result<UInt32>::Failure(result.error);
}

Result<RaycastHit> PhysicsWorld::Raycast(const Vector<ColliderComponent*>& colliders, Vec3 origin, Vec3 direction,
                                         Float32 maxDistance, LayerMask mask)
{
	if (!Finite(origin) || !Finite(direction) || Dot(direction, direction) <= 1.e-10f)
	{
		return {};
	}
	auto synced = state->Synchronize(colliders, false);
	if (!synced)
	{
		return Result<RaycastHit>::Failure(synced.error);
	}
	Physics::RaycastQuery query;
	query.origin = origin;
	query.direction = direction;
	query.maxDistance = maxDistance;
	query.layerMask = mask.value;
	auto cast = state->backend->Raycast(query);
	if (!cast)
	{
		return Result<RaycastHit>::Failure(cast.error);
	}
	if (!cast.value.hit)
	{
		return {};
	}
	RaycastHit hit;
	hit.collider = ToComponentId(cast.value.collider);
	hit.rigidbody = ToComponentId(cast.value.rigidbody);
	hit.point = cast.value.point;
	hit.normal = cast.value.normal;
	hit.distance = cast.value.distance;
	return Result<RaycastHit>::Success(hit);
}

Result<void> PhysicsWorld::Step(const Vector<ColliderComponent*>& colliders, Float32 seconds,
                                Vector<PhysicsContact>& events)
{
	auto synced = state->Synchronize(colliders, true);
	if (!synced)
	{
		return synced;
	}
	auto stepped = state->backend->Step(seconds);
	if (!stepped)
	{
		return Result<void>::Failure(stepped.error);
	}
	Vector<Writeback> dynamic;
	dynamic.reserve(stepped.value.size());
	for (const auto& pose : stepped.value)
	{
		const auto binding = state->dynamics.find(pose.rigidbody.index);
		if (binding == state->dynamics.end() || binding->second.id != ToComponentId(pose.rigidbody))
		{
			return Result<void>::Failure("Physics backend returned an unknown dynamic body");
		}
		dynamic.push_back({binding->second.rigidbody, pose, binding->second.depth});
	}
	// Convert world poses to local space only after each dynamic ancestor has its new pose.
	std::sort(dynamic.begin(), dynamic.end(), [](const Writeback& a, const Writeback& b) { return a.depth < b.depth; });
	for (const auto& item : dynamic)
	{
		auto applied = ApplyPose(item);
		if (!applied)
		{
			return applied;
		}
	}
	Vector<Physics::ContactEvent> backendEvents;
	state->backend->FinishContacts(backendEvents);
	for (const auto& event : backendEvents)
	{
		PhysicsContact contact;
		contact.self = ToComponentId(event.self);
		contact.other = ToComponentId(event.other);
		contact.otherRigidbody = ToComponentId(event.otherRigidbody);
		contact.phase = ToContactPhase(event.phase);
		contact.point = event.point;
		contact.normal = event.normal;
		contact.relativeVelocity = event.relativeVelocity;
		contact.trigger = event.trigger;
		events.push_back(contact);
	}
	return {};
}
} // namespace Ursa
