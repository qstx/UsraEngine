using Ursa.Bindings;

namespace Ursa;

[WireValue]
internal struct PhysicsContactValue
{
	public NativeHandle Owner;
	public NativeHandle Collider;
	public NativeHandle Rigidbody;
	public Vector3 Point;
	public Vector3 Normal;
	public Vector3 RelativeVelocity;
	public uint Phase;
	public bool IsSphere;
	public bool Trigger;
}

public readonly struct Collision
{
	internal Collision(PhysicsContactValue value)
	{
		Point = value.Point;
		Normal = value.Normal;
		RelativeVelocity = value.RelativeVelocity;
		if (value.Owner.kind == 0) return;
		var owner = Ursa.GameObject.FromHandle(value.Owner);
		Collider = value.IsSphere ? new SphereColliderComponent() : new BoxColliderComponent();
		Collider.AttachNative(owner, value.Collider);
		if (value.Rigidbody.kind != 0)
		{
			Rigidbody = new RigidbodyComponent();
			Rigidbody.AttachNative(owner, value.Rigidbody);
		}
	}

	public ColliderComponent? Collider { get; }
	public RigidbodyComponent? Rigidbody { get; }
	public GameObject? GameObject => Collider?.GameObject;
	public Transform? Transform => GameObject?.Transform;
	public Vector3 Point { get; }
	public Vector3 Normal { get; }
	public Vector3 RelativeVelocity { get; }
}
