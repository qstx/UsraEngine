#pragma once

#include <Scene/PhysicsComponents.hpp>

namespace Ursa
{
class PhysicsWorld final
{
public:
	PhysicsWorld();
	~PhysicsWorld();
	Result<void> Step(const Vector<ColliderComponent*>& colliders, Float32 seconds);

private:
	struct State;
	std::unique_ptr<State> state;
};
} // namespace Ursa
