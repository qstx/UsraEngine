using System;
using Numerics = System.Numerics;

namespace Ursa;

public partial struct Quaternion : IEquatable<Quaternion>
{
	public static Quaternion Identity => new(0, 0, 0, 1);
	private readonly Numerics.Quaternion Value => new(X, Y, Z, W);
	private static Quaternion From(Numerics.Quaternion q) => new(q.X, q.Y, q.Z, q.W);

	[System.Text.Json.Serialization.JsonIgnore]
	public readonly Quaternion Normalized => Value.LengthSquared() <= 1e-12f
		? Identity : From(Numerics.Quaternion.Normalize(Value));

	public void Normalize() => this = Normalized;
	public static Quaternion operator *(Quaternion a, Quaternion b) => From(a.Value * b.Value);

	public static Vector3 operator *(Quaternion rotation, Vector3 point)
	{
		var result = Numerics.Vector3.Transform(new Numerics.Vector3(point.X, point.Y, point.Z), rotation.Normalized.Value);
		return new(result.X, result.Y, result.Z);
	}

	public static Quaternion Inverse(Quaternion rotation) => rotation.Value.LengthSquared() <= 1e-12f
		? Identity : From(Numerics.Quaternion.Inverse(rotation.Value));

	public static Quaternion AngleAxis(float degrees, Vector3 axis)
	{
		Vector3 unit = axis.Normalized;
		return unit == Vector3.Zero ? Identity : From(Numerics.Quaternion.CreateFromAxisAngle(
			new Numerics.Vector3(unit.X, unit.Y, unit.Z), degrees * Mathf.Deg2Rad));
	}

	// Apply Z, then X, then Y, in degrees.
	public static Quaternion Euler(float x, float y, float z) =>
		From(Numerics.Quaternion.CreateFromYawPitchRoll(y * Mathf.Deg2Rad, x * Mathf.Deg2Rad, z * Mathf.Deg2Rad));

	public static Quaternion Euler(Vector3 degrees) => Euler(degrees.X, degrees.Y, degrees.Z);

	public static Quaternion LookRotation(Vector3 forward) => LookRotation(forward, Vector3.Up);

	public static Quaternion LookRotation(Vector3 forward, Vector3 upwards)
	{
		Vector3 z = forward.Normalized;
		if (z == Vector3.Zero) return Identity;
		Vector3 x = Vector3.Cross(upwards.Normalized, z).Normalized;
		if (x == Vector3.Zero)
		{
			// Without a usable up vector choose the shortest rotation from +Z.
			Vector3 axis = Vector3.Cross(Vector3.Forward, z);
			if (axis.SqrMagnitude < 1e-10f) return z.Z < 0 ? AngleAxis(180, Vector3.Up) : Identity;
			return AngleAxis(MathF.Atan2(axis.Magnitude, z.Z) * Mathf.Rad2Deg, axis);
		}
		Vector3 y = Vector3.Cross(z, x);
		return From(Numerics.Quaternion.CreateFromRotationMatrix(new Numerics.Matrix4x4(
			x.X, x.Y, x.Z, 0,
			y.X, y.Y, y.Z, 0,
			z.X, z.Y, z.Z, 0,
			0, 0, 0, 1))).Normalized;
	}

	public static float Dot(Quaternion a, Quaternion b) => Numerics.Quaternion.Dot(a.Value, b.Value);

	public static float Angle(Quaternion a, Quaternion b)
	{
		float dot = MathF.Abs(Dot(a.Normalized, b.Normalized));
		return dot >= 1 - 1e-6f ? 0 : 2 * MathF.Acos(dot) * Mathf.Rad2Deg;
	}

	public static Quaternion Lerp(Quaternion a, Quaternion b, float t) =>
		From(Numerics.Quaternion.Lerp(a.Normalized.Value, b.Normalized.Value, Mathf.Clamp01(t)));

	public static Quaternion Slerp(Quaternion a, Quaternion b, float t) =>
		SlerpUnclamped(a, b, Mathf.Clamp01(t));

	public static Quaternion SlerpUnclamped(Quaternion a, Quaternion b, float t) =>
		From(Numerics.Quaternion.Slerp(a.Normalized.Value, b.Normalized.Value, t)).Normalized;

	public static Quaternion RotateTowards(Quaternion from, Quaternion to, float maxDegreesDelta)
	{
		float angle = Angle(from, to);
		return angle == 0 ? to : SlerpUnclamped(from, to, Mathf.Clamp(maxDegreesDelta, angle - 180, angle) / angle);
	}

	public static bool operator ==(Quaternion a, Quaternion b) => Dot(a, b) > 1 - 1e-6f;
	public static bool operator !=(Quaternion a, Quaternion b) => !(a == b);
	public readonly bool Equals(Quaternion other) => Value.Equals(other.Value);
	public override readonly bool Equals(object? obj) => obj is Quaternion other && Equals(other);
	public override readonly int GetHashCode() => Value.GetHashCode();
}
