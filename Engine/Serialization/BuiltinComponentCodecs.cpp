#include <Serialization/ComponentRegistry.hpp>
#include <Animation/AnimatorComponent.hpp>
#include <Scene/PhysicsComponents.hpp>
#include <Scene/CharacterControllerComponent.hpp>
#include <Scripting/ScriptBehaviourComponent.hpp>

namespace Ursa
{
Result<void> RegisterBuiltinComponents(ComponentRegistry& registry)
{
	auto result = registry.RegisterSerializable<CameraComponent>("ursa.Camera", 1,
	                                                             [](const GameObject::Ptr& owner, ComponentLoadContext&)
	                                                             { return owner->AddComponent<CameraComponent>(); });
	if (result)
	{
		result = registry.RegisterSerializable<MeshFilterComponent>(
		    "ursa.MeshFilter", 1, [](const GameObject::Ptr& owner, ComponentLoadContext&)
		    { return owner->AddComponent<MeshFilterComponent>(); });
	}
	if (result)
	{
		result = registry.RegisterSerializable<MeshRendererComponent>(
		    "ursa.MeshRenderer", 2, [](const GameObject::Ptr& owner, ComponentLoadContext&)
		    { return owner->AddComponent<MeshRendererComponent>(); });
	}
	if (result)
	{
		result = registry.RegisterSerializable<SkinnedMeshRendererComponent>(
		    "ursa.SkinnedMeshRenderer", 2, [](const GameObject::Ptr& owner, ComponentLoadContext&)
		    { return owner->AddComponent<SkinnedMeshRendererComponent>(); });
	}
	if (result)
	{
		result = registry.RegisterSerializable<AnimatorComponent>(
		    "ursa.Animator", 1, [](const GameObject::Ptr& owner, ComponentLoadContext&)
		    { return owner->AddComponent<AnimatorComponent>(); });
	}
	if (result)
	{
		result = registry.RegisterSerializable<DirectionalLightComponent>(
		    "ursa.DirectionalLight", 1, [](const GameObject::Ptr& owner, ComponentLoadContext&)
		    { return owner->AddComponent<DirectionalLightComponent>(); });
	}
	if (result)
	{
		result = registry.RegisterSerializable<PointLightComponent>(
		    "ursa.PointLight", 1, [](const GameObject::Ptr& owner, ComponentLoadContext&)
		    { return owner->AddComponent<PointLightComponent>(); });
	}
	if (result)
	{
		result = registry.RegisterSerializable<Scripting::ScriptBehaviourComponent>(
		    "ursa.ScriptBehaviour", 1, [](const GameObject::Ptr& owner, ComponentLoadContext&)
		    { return owner->AddComponent<Scripting::ScriptBehaviourComponent>(String{}); });
	}
	if (result)
	{
		result = registry.RegisterSerializable<CharacterControllerComponent>(
		    "ursa.CharacterController", 1, [](const GameObject::Ptr& owner, ComponentLoadContext&)
		    { return owner->AddComponent<CharacterControllerComponent>(); });
	}
	if (result)
	{
		result = registry.RegisterSerializable<RigidbodyComponent>(
		    "ursa.Rigidbody", 1, [](const GameObject::Ptr& owner, ComponentLoadContext&)
		    { return owner->AddComponent<RigidbodyComponent>(); });
	}
	if (result)
	{
		result = registry.RegisterSerializable<BoxColliderComponent>(
		    "ursa.BoxCollider", 1, [](const GameObject::Ptr& owner, ComponentLoadContext&)
		    { return owner->AddComponent<BoxColliderComponent>(); });
	}
	if (result)
	{
		result = registry.RegisterSerializable<SphereColliderComponent>(
		    "ursa.SphereCollider", 1, [](const GameObject::Ptr& owner, ComponentLoadContext&)
		    { return owner->AddComponent<SphereColliderComponent>(); });
	}
	return result;
}
} // namespace Ursa
