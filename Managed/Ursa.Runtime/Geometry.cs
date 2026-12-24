using System;

namespace Ursa;

public struct Ray
{
	private Vector3 direction;

	public Ray(Vector3 origin, Vector3 direction)
	{
		Origin = origin;
		this.direction = direction.Normalized;
	}

	public Vector3 Origin { readonly get; set; }
	public Vector3 Direction
	{
		readonly get => direction;
		set => direction = value.Normalized;
	}

	public readonly Vector3 GetPoint(float distance) => Origin + direction * distance;
}

public partial struct Bounds
{
	public Bounds(Vector3 center, Vector3 size)
	{
		Minimum = center - size * 0.5f;
		Maximum = center + size * 0.5f;
		Empty = false;
	}

	[System.Text.Json.Serialization.JsonIgnore]
	public readonly Vector3 Center => (Minimum + Maximum) * 0.5f;
	[System.Text.Json.Serialization.JsonIgnore]
	public readonly Vector3 Size => Maximum - Minimum;
	[System.Text.Json.Serialization.JsonIgnore]
	public readonly Vector3 Extents => Size * 0.5f;
	[System.Text.Json.Serialization.JsonIgnore]
	public readonly Vector3 Min => Minimum;
	[System.Text.Json.Serialization.JsonIgnore]
	public readonly Vector3 Max => Maximum;

	public void SetMinMax(Vector3 min, Vector3 max)
	{
		Minimum = min;
		Maximum = max;
		Empty = false;
	}

	public void Encapsulate(Vector3 point)
	{
		if (Empty)
		{
			SetMinMax(point, point);
			return;
		}
		Vector3 min = Min, max = Max;
		SetMinMax(new(MathF.Min(min.X, point.X), MathF.Min(min.Y, point.Y), MathF.Min(min.Z, point.Z)),
			new(MathF.Max(max.X, point.X), MathF.Max(max.Y, point.Y), MathF.Max(max.Z, point.Z)));
	}

	public readonly bool Contains(Vector3 point)
	{
		return !Empty && point.X >= Min.X && point.X <= Max.X &&
			point.Y >= Min.Y && point.Y <= Max.Y && point.Z >= Min.Z && point.Z <= Max.Z;
	}

	public readonly bool Intersects(Bounds other)
	{
		return !Empty && !other.Empty && Min.X <= other.Max.X && Max.X >= other.Min.X &&
			Min.Y <= other.Max.Y && Max.Y >= other.Min.Y && Min.Z <= other.Max.Z && Max.Z >= other.Min.Z;
	}

	public readonly bool IntersectRay(Ray ray) => IntersectRay(ray, out _);

	public readonly bool IntersectRay(Ray ray, out float distance)
	{
		distance = 0;
		Vector3 origin = ray.Origin - Center, direction = ray.Direction;
		float near = 0, far = float.PositiveInfinity;
		if (Empty || direction == Vector3.Zero ||
			!Clip(origin.X, direction.X, Extents.X, ref near, ref far) ||
			!Clip(origin.Y, direction.Y, Extents.Y, ref near, ref far) ||
			!Clip(origin.Z, direction.Z, Extents.Z, ref near, ref far)) return false;
		distance = near;
		return true;
	}

	private static bool Clip(float origin, float direction, float extent, ref float near, ref float far)
	{
		if (direction == 0) return MathF.Abs(origin) <= extent;
		float a = (-extent - origin) / direction, b = (extent - origin) / direction;
		near = MathF.Max(near, MathF.Min(a, b));
		far = MathF.Min(far, MathF.Max(a, b));
		return near <= far;
	}
}
