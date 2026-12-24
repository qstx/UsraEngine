#pragma once

#include <BindingTypes.generated.hpp>
#include <Scripting/Bindings/BindingHostServices.hpp>

namespace Ursa::Scripting
{
class ManagedSceneApi;
}

namespace Ursa::Scripting::Bindings
{
struct RuntimeServices
{
	static Result<bool> CpuMarkersEnabled(BindingCall& call);
	static Result<UInt64> RegisterCpuMarker(BindingCall& call, const Utf8View& name, const Utf8View& file,
	                                        const Utf8View& function, Int32 line);
	static Result<UInt64> BeginCpuMarker(BindingCall& call, UInt64 marker);
	static Result<void> EndCpuMarker(BindingCall& call, UInt64 token);

	using Handle = Wire::Value_Ursa_NativeHandle;
	using LocalValue = Wire::Value_Ursa_LocalTransformValue;
	using MatrixValue = Wire::Value_Ursa_Matrix4x4;
	using RotationValue = Wire::Value_Ursa_Quaternion;
	using VectorValue = Wire::Value_Ursa_Vector3;
	using Projection = Wire::Value_Ursa_CameraProjection;
	using CameraSettingsValue = Wire::Value_Ursa_CameraRenderingSettings;
	using DirectionalLightShadowSettings = Wire::Value_Ursa_DirectionalLightShadowSettings;
	using RendererShadowSettings = Wire::Value_Ursa_RendererShadowSettings;
	static ManagedSceneApi& SceneApi(BindingCall& call);
	static Result<Handle> CreateGameObject(BindingCall& call, const Utf8View& name);
	static Result<Utf8View> GetName(BindingCall& call, const Handle& handle);
	static Result<void> SetName(BindingCall& call, const Handle& handle, const Utf8View& name);
	static Result<Utf8View> GetTag(BindingCall& call, const Handle& handle);
	static Result<void> SetTag(BindingCall& call, const Handle& handle, const Utf8View& tag);
	static Result<bool> GetActiveInHierarchy(BindingCall& call, const Handle& handle);
	static Result<Handle> FindActiveGameObject(BindingCall& call, const Utf8View& query, bool byTag);
	static Result<MatrixValue> GetWorldMatrix(BindingCall& call, const Handle& handle);
	static Result<RotationValue> GetWorldRotation(BindingCall& call, const Handle& handle);
	static Result<void> SetWorldRotation(BindingCall& call, const Handle& handle, const RotationValue& rotation);
	static Result<bool> GetActive(BindingCall& call, const Handle& handle);
	static Result<void> SetActive(BindingCall& call, const Handle& handle, bool active);
	static Result<Handle> GetParent(BindingCall& call, const Handle& handle);
	static Result<DataView> GetChildren(BindingCall& call, const Handle& handle);
	static Result<void> SetParent(BindingCall& call, const Handle& handle, const Handle& parent);
	static Result<void> DestroyGameObject(BindingCall& call, const Handle& handle, Float32 delaySeconds);
	static Result<Int32> GetLayer(BindingCall& call, const Handle& handle);
	static Result<void> SetLayer(BindingCall& call, const Handle& handle, Int32 layer);
	static Result<Handle> InstantiatePrefab(BindingCall& call, const Utf8View& guid, UInt64 localFileId);
	static Result<Handle> CreatePrimitive(BindingCall& call, Int32 type);
	static Result<Utf8View> GetGameObjectPersistentId(BindingCall& call, const Handle& handle);
	static Result<Handle> ResolveGameObjectPersistentId(BindingCall& call, const Utf8View& id);
	static Result<Handle> AddComponent(BindingCall& call, const Handle& owner, const Utf8View& typeId);
	static Result<DataView> GetComponents(BindingCall& call, const Handle& owner);
	static Result<Utf8View> GetComponentType(BindingCall& call, const Handle& component);
	static Result<Handle> GetComponentOwner(BindingCall& call, const Handle& component);
	template <class T> static T& PhysicsComponent(BindingCall& call, const Handle& component, bool write);
	using RaycastHitValue = Wire::Value_Ursa_RaycastHitValue;
	static Result<RaycastHitValue> Raycast(BindingCall& call, const VectorValue& origin, const VectorValue& direction,
	                                       Float32 maxDistance, Int32 layerMask);
	using CharacterValue = Wire::Value_Ursa_CharacterSettings;
	static Result<CharacterValue> GetCharacterSettings(BindingCall& call, const Handle& component);
	static Result<void> SetCharacterSettings(BindingCall& call, const Handle& component, const CharacterValue& value);
	static Result<bool> GetCharacterGrounded(BindingCall& call, const Handle& component);
	static Result<UInt32> MoveCharacter(BindingCall& call, const Handle& component, const VectorValue& displacement);
	static Result<Float32> GetRigidbodyMass(BindingCall& call, const Handle& component);
	static Result<void> SetRigidbodyMass(BindingCall& call, const Handle& component, Float32 value);
	static Result<bool> GetRigidbodyUseGravity(BindingCall& call, const Handle& component);
	static Result<void> SetRigidbodyUseGravity(BindingCall& call, const Handle& component, bool value);
	static Result<VectorValue> GetRigidbodyLinearVelocity(BindingCall& call, const Handle& component);
	static Result<void> SetRigidbodyLinearVelocity(BindingCall& call, const Handle& component,
	                                               const VectorValue& value);
	static Result<VectorValue> GetBoxColliderSize(BindingCall& call, const Handle& component);
	static Result<void> SetBoxColliderSize(BindingCall& call, const Handle& component, const VectorValue& value);
	static Result<bool> GetColliderIsTrigger(BindingCall& call, const Handle& component);
	static Result<void> SetColliderIsTrigger(BindingCall& call, const Handle& component, bool value);
	static Result<Float32> GetSphereColliderRadius(BindingCall& call, const Handle& component);
	static Result<void> SetSphereColliderRadius(BindingCall& call, const Handle& component, Float32 value);
	static Result<bool> GetComponentEnabled(BindingCall& call, const Handle& component);
	static Result<void> SetComponentEnabled(BindingCall& call, const Handle& component, bool enabled);
	static Result<bool> IsComponentActive(BindingCall& call, const Handle& component);
	static Result<void> RemoveComponent(BindingCall& call, const Handle& component);
	static Result<Handle> AddBehaviour(BindingCall& call, const Handle& owner, const Utf8View& typeName, UInt64 token);
	static Result<Utf8View> GetComponentPersistentId(BindingCall& call, const Handle& component);
	static Result<Handle> ResolveComponentPersistentId(BindingCall& call, const Utf8View& id);
	static Result<LocalValue> GetLocalTransform(BindingCall& call, const Handle& handle);
	static Result<void> SetLocalTransform(BindingCall& call, const Handle& handle, const LocalValue& value);
	static Result<VectorValue> GetWorldPosition(BindingCall& call, const Handle& handle);
	static Result<void> SetWorldPosition(BindingCall& call, const Handle& handle, const VectorValue& value);
	static Result<Projection> GetCameraProjection(BindingCall& call, const Handle& camera);
	static Result<void> SetCameraProjection(BindingCall& call, const Handle& camera, const Projection& value);
	static Result<CameraSettingsValue> GetCameraRenderingSettings(BindingCall& call, const Handle& camera);
	static Result<void> SetCameraRenderingSettings(BindingCall& call, const Handle& camera,
	                                               const CameraSettingsValue& value);
	static Result<DirectionalLightShadowSettings> GetDirectionalLightShadowSettings(BindingCall& call,
	                                                                                const Handle& light);
	static Result<void> SetDirectionalLightShadowSettings(BindingCall& call, const Handle& light,
	                                                      const DirectionalLightShadowSettings& value);
	static Result<RendererShadowSettings> GetRendererShadowSettings(BindingCall& call, const Handle& renderer);
	static Result<void> SetRendererShadowSettings(BindingCall& call, const Handle& renderer,
	                                              const RendererShadowSettings& value);
	static BindingHostAccess HostApi(BindingCall& call);
	static Result<Wire::Value_Ursa_InputState> GetInput(BindingCall& call);
	static Result<void> SetCursorLocked(BindingCall& call, bool locked);
	static Result<Wire::Value_Ursa_TimeState> GetTime(BindingCall& call);
	static Result<bool> CanResumeCoroutines(BindingCall& call, const Handle& component);
	static Result<void> TrackCoroutines(BindingCall& call, const Handle& component, bool active);
	static Result<void> SetTimeScale(BindingCall& call, Float32 value);
	static Result<void> WriteLog(BindingCall& call, UInt32 level, const Utf8View& message);
	static Result<void> ReportHostMessage(BindingCall& call, UInt32 level, const Utf8View& message);
	static Result<DataView> ReadFile(BindingCall& call, const Utf8View& path);
	static Result<void> WriteFile(BindingCall& call, const Utf8View& path, const DataView& bytes);
	static Result<void> SetWindowTitle(BindingCall& call, const Utf8View& title);
};
} // namespace Ursa::Scripting::Bindings
