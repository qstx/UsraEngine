#include <Scripting/Bindings/RuntimeServices.hpp>
#include <Scripting/Bindings/BindingHandles.hpp>
#include <Scripting/Bindings/BindingMath.hpp>
#include <Scripting/ManagedSceneApi.hpp>
#include <Scene/PhysicsComponents.hpp>
#include <Scene/CharacterControllerComponent.hpp>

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

Result<RuntimeServices::RaycastHitValue> RuntimeServices::Raycast(BindingCall& call, const VectorValue& origin,
                                                                  const VectorValue& direction, Float32 maxDistance,
                                                                  Int32 layerMask)
{
	auto& api = SceneApi(call);
	api.RequireGameExecution();
	const auto hit = TakeBindingResult(api.scene.Raycast(ReadVector3(origin), ReadVector3(direction), maxDistance,
	                                                     LayerMask{static_cast<UInt32>(layerMask)}));
	RaycastHitValue result{};
	if (hit.collider)
	{
		auto* collider = api.scene.GetComponent(hit.collider);
		const auto owner = collider->GetGameObject();
		result.F_Owner = WriteManagedHandle<Handle>(TakeBindingResult(api.Register(owner)));
		result.F_Collider = WriteManagedHandle<Handle>(TakeBindingResult(api.RegisterComponent(collider, owner)));
		if (hit.rigidbody)
		{
			result.F_Rigidbody = WriteManagedHandle<Handle>(
			    TakeBindingResult(api.RegisterComponent(api.scene.GetComponent(hit.rigidbody), owner)));
		}
		result.F_IsSphere = dynamic_cast<SphereColliderComponent*>(collider) != nullptr;
		result.F_Point = WriteVector3<VectorValue>(hit.point);
		result.F_Normal = WriteVector3<VectorValue>(hit.normal);
		result.F_Distance = hit.distance;
	}
	return Result<RaycastHitValue>::Success(result);
}

Result<RuntimeServices::CharacterValue> RuntimeServices::GetCharacterSettings(BindingCall& call,
                                                                              const Handle& component)
{
	const auto& config = PhysicsComponent<CharacterControllerComponent>(call, component, false).Settings();
	return Result<CharacterValue>::Success({config.height, config.radius, config.stepOffset, config.slopeLimit});
}

Result<void> RuntimeServices::SetCharacterSettings(BindingCall& call, const Handle& component,
                                                   const CharacterValue& value)
{
	return PhysicsComponent<CharacterControllerComponent>(call, component, true)
	    .SetSettings({value.F_Height, value.F_Radius, value.F_StepOffset, value.F_SlopeLimit});
}

Result<bool> RuntimeServices::GetCharacterGrounded(BindingCall& call, const Handle& component)
{
	return Result<bool>::Success(PhysicsComponent<CharacterControllerComponent>(call, component, false).IsGrounded());
}

Result<UInt32> RuntimeServices::MoveCharacter(BindingCall& call, const Handle& component,
                                              const VectorValue& displacement)
{
	SceneApi(call).RequireGameExecution();
	return PhysicsComponent<CharacterControllerComponent>(call, component, true).Move(ReadVector3(displacement));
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

Result<bool> RuntimeServices::GetColliderIsTrigger(BindingCall& call, const Handle& component)
{
	return Result<bool>::Success(PhysicsComponent<ColliderComponent>(call, component, false).isTrigger);
}

Result<void> RuntimeServices::SetColliderIsTrigger(BindingCall& call, const Handle& component, bool value)
{
	PhysicsComponent<ColliderComponent>(call, component, true).isTrigger = value;
	return {};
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
