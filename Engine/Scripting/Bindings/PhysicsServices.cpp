#include <Scripting/Bindings/RuntimeServices.hpp>
#include <Scripting/Bindings/BindingHandles.hpp>
#include <Scripting/Bindings/BindingMath.hpp>
#include <Scripting/ManagedSceneApi.hpp>
#include <Scene/PhysicsComponents.hpp>

namespace Ursa::Scripting::Bindings
{
template <class T> T& RuntimeServices::PhysicsComponent(BindingCall& call, const Handle& component, bool write)
{
	auto& api = SceneApi(call);
	if (write)
	{
		api.RequireSceneMutation();
	}
	auto* value = dynamic_cast<T*>(TakeBindingResult(api.ResolveComponent(ReadManagedHandle(component))));
	if (!value)
	{
		throw std::invalid_argument("Physics component type mismatch");
	}
	return *value;
}

Result<Float32> RuntimeServices::GetRigidbodyMass(BindingCall& call, const Handle& component)
{
	return Result<Float32>::Success(PhysicsComponent<RigidbodyComponent>(call, component, false).Mass());
}

Result<void> RuntimeServices::SetRigidbodyMass(BindingCall& call, const Handle& component, Float32 value)
{
	return PhysicsComponent<RigidbodyComponent>(call, component, true).SetMass(value);
}

Result<bool> RuntimeServices::GetRigidbodyUseGravity(BindingCall& call, const Handle& component)
{
	return Result<bool>::Success(PhysicsComponent<RigidbodyComponent>(call, component, false).useGravity);
}

Result<void> RuntimeServices::SetRigidbodyUseGravity(BindingCall& call, const Handle& component, bool value)
{
	PhysicsComponent<RigidbodyComponent>(call, component, true).useGravity = value;
	return {};
}

Result<RuntimeServices::VectorValue> RuntimeServices::GetRigidbodyLinearVelocity(BindingCall& call,
                                                                                 const Handle& component)
{
	return Result<VectorValue>::Success(
	    WriteVector3<VectorValue>(PhysicsComponent<RigidbodyComponent>(call, component, false).LinearVelocity()));
}

Result<void> RuntimeServices::SetRigidbodyLinearVelocity(BindingCall& call, const Handle& component,
                                                         const VectorValue& value)
{
	return PhysicsComponent<RigidbodyComponent>(call, component, true).SetLinearVelocity(ReadVector3(value));
}

Result<RuntimeServices::VectorValue> RuntimeServices::GetBoxColliderSize(BindingCall& call, const Handle& component)
{
	return Result<VectorValue>::Success(
	    WriteVector3<VectorValue>(PhysicsComponent<BoxColliderComponent>(call, component, false).Size()));
}

Result<void> RuntimeServices::SetBoxColliderSize(BindingCall& call, const Handle& component, const VectorValue& value)
{
	return PhysicsComponent<BoxColliderComponent>(call, component, true).SetSize(ReadVector3(value));
}

Result<Float32> RuntimeServices::GetSphereColliderRadius(BindingCall& call, const Handle& component)
{
	return Result<Float32>::Success(PhysicsComponent<SphereColliderComponent>(call, component, false).Radius());
}

Result<void> RuntimeServices::SetSphereColliderRadius(BindingCall& call, const Handle& component, Float32 value)
{
	return PhysicsComponent<SphereColliderComponent>(call, component, true).SetRadius(value);
}
} // namespace Ursa::Scripting::Bindings
