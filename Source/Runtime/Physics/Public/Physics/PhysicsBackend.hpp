#pragma once

#include <Core/Containers.hpp>
#include <Core/Result.hpp>
#include <Physics/PhysicsTypes.hpp>
#include <memory>

namespace Ursa
{
namespace Physics
{
class PhysicsBackend
{
public:
	virtual ~PhysicsBackend() = default;

	// Reconcile bodies in input order. Unseen records are removed after all inputs succeed.
	// captureDynamics loads gravity and velocity for dynamic bodies and selects poses returned by Step.
	virtual Result<void> Synchronize(const Vector<ColliderState>& colliders, bool captureDynamics) = 0;
	virtual Result<CharacterMoveResult> MoveCharacter(const CharacterMoveParameters& parameters) = 0;
	virtual Result<RaycastResult> Raycast(const RaycastQuery& query) = 0;

	// Step returns dynamic world poses. Contact events are committed separately after scene writeback succeeds.
	virtual Result<Vector<BodyPose>> Step(Float32 seconds) = 0;
	virtual void FinishContacts(Vector<ContactEvent>& events) = 0;
};

std::unique_ptr<PhysicsBackend> CreatePhysicsBackend();
} // namespace Physics
} // namespace Ursa
