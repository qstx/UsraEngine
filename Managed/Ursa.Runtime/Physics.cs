using Ursa.Bindings;

namespace Ursa;

[WireValue]
internal struct RaycastHitValue
{
	public NativeHandle Owner;
	public NativeHandle Collider;
	public NativeHandle Rigidbody;
	public Vector3 Point;
	public Vector3 Normal;
	public float Distance;
	public bool IsSphere;
}

public readonly struct RaycastHit
{
	private readonly RaycastHitValue value;

	internal RaycastHit(RaycastHitValue value) => this.value = value;

	public Vector3 Point => value.Point;
	public Vector3 Normal => value.Normal;
	public float Distance => value.Distance;
	public GameObject? GameObject => value.Owner.kind == 0 ? null : Ursa.GameObject.FromHandle(value.Owner);
	public Transform? Transform => GameObject?.Transform;

	public ColliderComponent? Collider
	{
		get
		{
			if (GameObject is not { } owner) return null;
			ColliderComponent collider = value.IsSphere ? new SphereColliderComponent() : new BoxColliderComponent();
			collider.AttachNative(owner, value.Collider);
			return collider;
		}
	}

	public RigidbodyComponent? Rigidbody
	{
		get
		{
			if (value.Rigidbody.kind == 0) return null;
			var body = new RigidbodyComponent();
			body.AttachNative(Ursa.GameObject.FromHandle(value.Owner), value.Rigidbody);
			return body;
		}
	}
}

public static partial class Physics
{
	public static bool Raycast(Vector3 origin, Vector3 direction, out RaycastHit hitInfo,
		float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers)
	{
		var value = NativeRuntimeBindings.Raycast(origin, direction, maxDistance, layerMask);
		hitInfo = new RaycastHit(value);
		return value.Collider.kind != 0;
	}

	public static bool Raycast(Vector3 origin, Vector3 direction,
		float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers) =>
		Raycast(origin, direction, out _, maxDistance, layerMask);

	public static bool Raycast(Ray ray, out RaycastHit hitInfo,
		float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers) =>
		Raycast(ray.Origin, ray.Direction, out hitInfo, maxDistance, layerMask);

	public static bool Raycast(Ray ray, float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers) =>
		Raycast(ray.Origin, ray.Direction, out _, maxDistance, layerMask);
}
