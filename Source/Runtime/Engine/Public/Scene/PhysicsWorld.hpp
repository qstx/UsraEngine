#pragma once

#include <Scene/PhysicsComponents.hpp>
#include <Scene/CharacterControllerComponent.hpp>
#include <Scene/PhysicsContact.hpp>
#include <Scene/LayerMask.hpp>
#include <Scene/RaycastHit.hpp>

namespace Ursa
{
class PhysicsWorld final
{
public:
	PhysicsWorld();
	~PhysicsWorld();
	Result<UInt32> MoveCharacter(const Vector<ColliderComponent*>& colliders, CharacterControllerComponent& controller,
	                             Vec3 displacement);
	Result<RaycastHit> Raycast(const Vector<ColliderComponent*>& colliders, Vec3 origin, Vec3 direction,
	                           Float32 maxDistance, LayerMask mask);
	Result<void> Step(const Vector<ColliderComponent*>& colliders, Float32 seconds, Vector<PhysicsContact>& events);

private:
	struct State;
	std::unique_ptr<State> state;
};
} // namespace Ursa
