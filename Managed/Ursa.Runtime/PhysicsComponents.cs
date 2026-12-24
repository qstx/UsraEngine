namespace Ursa;

[NativeComponentType("ursa.Rigidbody")]
public sealed class RigidbodyComponent : Component
{
	public float Mass
	{
		get => NativeRuntimeBindings.GetRigidbodyMass(NativeHandle);
		set => NativeRuntimeBindings.SetRigidbodyMass(NativeHandle, value);
	}

	public bool UseGravity
	{
		get => NativeRuntimeBindings.GetRigidbodyUseGravity(NativeHandle);
		set => NativeRuntimeBindings.SetRigidbodyUseGravity(NativeHandle, value);
	}

	public Vector3 LinearVelocity
	{
		get => NativeRuntimeBindings.GetRigidbodyLinearVelocity(NativeHandle);
		set => NativeRuntimeBindings.SetRigidbodyLinearVelocity(NativeHandle, value);
	}
}

public abstract class ColliderComponent : Component
{
	public bool IsTrigger
	{
		get => NativeRuntimeBindings.GetColliderIsTrigger(NativeHandle);
		set => NativeRuntimeBindings.SetColliderIsTrigger(NativeHandle, value);
	}
}

[NativeComponentType("ursa.BoxCollider")]
public sealed class BoxColliderComponent : ColliderComponent
{
	public Vector3 Size
	{
		get => NativeRuntimeBindings.GetBoxColliderSize(NativeHandle);
		set => NativeRuntimeBindings.SetBoxColliderSize(NativeHandle, value);
	}
}

[NativeComponentType("ursa.SphereCollider")]
public sealed class SphereColliderComponent : ColliderComponent
{
	public float Radius
	{
		get => NativeRuntimeBindings.GetSphereColliderRadius(NativeHandle);
		set => NativeRuntimeBindings.SetSphereColliderRadius(NativeHandle, value);
	}
}
