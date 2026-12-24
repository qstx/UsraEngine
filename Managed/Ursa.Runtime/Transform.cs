using System;

namespace Ursa;

public sealed class Transform : IEquatable<Transform>
{
	public InstanceId GetInstanceID() => new(handle, transform: true);

	public bool Equals(Transform? other) => other is not null && GetInstanceID() == other.GetInstanceID();
	public override bool Equals(object? obj) => obj is Transform other && Equals(other);
	public override int GetHashCode() => GetInstanceID().GetHashCode();
	public static bool operator ==(Transform? a, Transform? b) => a is null ? b is null : a.Equals(b);
	public static bool operator !=(Transform? a, Transform? b) => !(a == b);

	private readonly NativeHandle handle;

	internal Transform(NativeHandle handle)
	{
		this.handle = handle;
	}

	public GameObject GameObject => GameObject.FromHandle(handle);

	/// <summary>Reparenting preserves local TRS, following GameObject.Parent.</summary>
	public Transform? Parent
	{
		get
		{
			NativeHandle parent = EngineApi.GetParent(handle);
			return parent.sessionId == 0 ? null : new Transform(parent);
		}
		set => EngineApi.SetParent(handle, value?.handle ?? default);
	}

	public int ChildCount => NativeRuntimeBindings.GetChildren(handle).Length;

	public Transform GetChild(int index)
	{
		NativeHandle[] children = NativeRuntimeBindings.GetChildren(handle);
		if ((uint)index >= children.Length) throw new ArgumentOutOfRangeException(nameof(index));
		return new Transform(children[index]);
	}

	public Quaternion Rotation
	{
		get => NativeRuntimeBindings.GetWorldRotation(handle);
		set => NativeRuntimeBindings.SetWorldRotation(handle, value);
	}

	public Matrix4x4 LocalToWorldMatrix => NativeRuntimeBindings.GetWorldMatrix(handle);
	public Matrix4x4 WorldToLocalMatrix => LocalToWorldMatrix.Inverse;
	public Vector3 Forward => Rotation * Vector3.Forward;
	public Vector3 Up => Rotation * Vector3.Up;
	public Vector3 Right => Rotation * Vector3.Right;

	public Vector3 TransformPoint(Vector3 point) => LocalToWorldMatrix.MultiplyPoint3x4(point);
	public Vector3 InverseTransformPoint(Vector3 point) => WorldToLocalMatrix.MultiplyPoint3x4(point);
	public Vector3 TransformVector(Vector3 vector) => LocalToWorldMatrix.MultiplyVector(vector);
	public Vector3 InverseTransformVector(Vector3 vector) => WorldToLocalMatrix.MultiplyVector(vector);
	public Vector3 TransformDirection(Vector3 direction) => Rotation * direction;
	public Vector3 InverseTransformDirection(Vector3 direction) => Quaternion.Inverse(Rotation) * direction;

	public void LookAt(Transform target) => LookAt(target.Position);
	public void LookAt(Vector3 target) => LookAt(target, Vector3.Up);

	public void LookAt(Vector3 target, Vector3 worldUp)
	{
		Vector3 direction = target - Position;
		if (direction != Vector3.Zero) Rotation = Quaternion.LookRotation(direction, worldUp);
	}

	public Vector3 Position
	{
		get => EngineApi.GetWorldPosition(handle);
		set => EngineApi.SetWorldPosition(handle, value);
	}

	public Vector3 LocalPosition
	{
		get => NativeRuntimeBindings.GetLocalTransform(handle).Position;
		set
		{
			LocalTransformValue current = NativeRuntimeBindings.GetLocalTransform(handle);
			current.Position = value;
			NativeRuntimeBindings.SetLocalTransform(handle, current);
		}
	}

	public Quaternion LocalRotation
	{
		get => NativeRuntimeBindings.GetLocalTransform(handle).Rotation;
		set
		{
			LocalTransformValue current = NativeRuntimeBindings.GetLocalTransform(handle);
			current.Rotation = value;
			NativeRuntimeBindings.SetLocalTransform(handle, current);
		}
	}

	public Vector3 LocalScale
	{
		get => NativeRuntimeBindings.GetLocalTransform(handle).Scale;
		set
		{
			LocalTransformValue current = NativeRuntimeBindings.GetLocalTransform(handle);
			current.Scale = value;
			NativeRuntimeBindings.SetLocalTransform(handle, current);
		}
	}
}
