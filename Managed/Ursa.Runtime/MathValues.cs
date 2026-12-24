using System;
using Ursa.Bindings;

namespace Ursa;

[WireValue]
public struct Vector2 : IEquatable<Vector2>
{
	public float X;
	public float Y;
	public Vector2(float x, float y) { X = x; Y = y; }

	public static Vector2 Zero => default;
	public static Vector2 One => new(1, 1);
	public static Vector2 Right => new(1, 0);
	public static Vector2 Left => -Right;
	public static Vector2 Up => new(0, 1);
	public static Vector2 Down => -Up;

	[System.Text.Json.Serialization.JsonIgnore]
	public readonly float SqrMagnitude => Dot(this, this);
	[System.Text.Json.Serialization.JsonIgnore]
	public readonly float Magnitude => MathF.Sqrt(SqrMagnitude);
	[System.Text.Json.Serialization.JsonIgnore]
	public readonly Vector2 Normalized
	{
		get
		{
			float length = Magnitude;
			return length > 1e-5f ? this / length : Zero;
		}
	}

	public void Normalize() => this = Normalized;
	public static Vector2 operator +(Vector2 a, Vector2 b) => new(a.X + b.X, a.Y + b.Y);
	public static Vector2 operator -(Vector2 a, Vector2 b) => new(a.X - b.X, a.Y - b.Y);
	public static Vector2 operator -(Vector2 v) => new(-v.X, -v.Y);
	public static Vector2 operator *(Vector2 v, float k) => new(v.X * k, v.Y * k);
	public static Vector2 operator *(float k, Vector2 v) => v * k;
	public static Vector2 operator /(Vector2 v, float k) => new(v.X / k, v.Y / k);
	public static float Dot(Vector2 a, Vector2 b) => a.X * b.X + a.Y * b.Y;
	public static Vector2 Scale(Vector2 a, Vector2 b) => new(a.X * b.X, a.Y * b.Y);
	public static float Distance(Vector2 a, Vector2 b) => (a - b).Magnitude;
	public static Vector2 Lerp(Vector2 a, Vector2 b, float t) => LerpUnclamped(a, b, Mathf.Clamp01(t));
	public static Vector2 LerpUnclamped(Vector2 a, Vector2 b, float t) => a + (b - a) * t;

	public static Vector2 MoveTowards(Vector2 current, Vector2 target, float maxDistanceDelta)
	{
		Vector2 delta = target - current;
		float distance = delta.Magnitude;
		return distance == 0 || distance <= maxDistanceDelta ? target : current + delta * (maxDistanceDelta / distance);
	}

	public static bool operator ==(Vector2 a, Vector2 b) => (a - b).SqrMagnitude < 1e-10f;
	public static bool operator !=(Vector2 a, Vector2 b) => !(a == b);
	public readonly bool Equals(Vector2 other) => X.Equals(other.X) && Y.Equals(other.Y);
	public override readonly bool Equals(object? obj) => obj is Vector2 other && Equals(other);
	public override readonly int GetHashCode() => HashCode.Combine(X, Y);
}

[WireValue]
public struct Vector3 : IEquatable<Vector3>
{
	public float X;
	public float Y;
	public float Z;
	public Vector3(float x, float y, float z) { X = x; Y = y; Z = z; }

	public static Vector3 Zero => default;
	public static Vector3 One => new(1, 1, 1);
	public static Vector3 Right => new(1, 0, 0);
	public static Vector3 Left => -Right;
	public static Vector3 Up => new(0, 1, 0);
	public static Vector3 Down => -Up;
	public static Vector3 Forward => new(0, 0, 1);
	public static Vector3 Back => -Forward;

	[System.Text.Json.Serialization.JsonIgnore]
	public readonly float SqrMagnitude => Dot(this, this);
	[System.Text.Json.Serialization.JsonIgnore]
	public readonly float Magnitude => MathF.Sqrt(SqrMagnitude);
	[System.Text.Json.Serialization.JsonIgnore]
	public readonly Vector3 Normalized
	{
		get
		{
			float length = Magnitude;
			return length > 1e-5f ? this / length : Zero;
		}
	}

	public void Normalize() => this = Normalized;
	public static Vector3 operator +(Vector3 a, Vector3 b) => new(a.X + b.X, a.Y + b.Y, a.Z + b.Z);
	public static Vector3 operator -(Vector3 a, Vector3 b) => new(a.X - b.X, a.Y - b.Y, a.Z - b.Z);
	public static Vector3 operator -(Vector3 v) => new(-v.X, -v.Y, -v.Z);
	public static Vector3 operator *(Vector3 v, float k) => new(v.X * k, v.Y * k, v.Z * k);
	public static Vector3 operator *(float k, Vector3 v) => v * k;
	public static Vector3 operator /(Vector3 v, float k) => new(v.X / k, v.Y / k, v.Z / k);
	public static float Dot(Vector3 a, Vector3 b) => a.X * b.X + a.Y * b.Y + a.Z * b.Z;
	public static Vector3 Scale(Vector3 a, Vector3 b) => new(a.X * b.X, a.Y * b.Y, a.Z * b.Z);
	public static float Distance(Vector3 a, Vector3 b) => (a - b).Magnitude;
	public static Vector3 Lerp(Vector3 a, Vector3 b, float t) => LerpUnclamped(a, b, Mathf.Clamp01(t));
	public static Vector3 LerpUnclamped(Vector3 a, Vector3 b, float t) => a + (b - a) * t;

	public static Vector3 MoveTowards(Vector3 current, Vector3 target, float maxDistanceDelta)
	{
		Vector3 delta = target - current;
		float distance = delta.Magnitude;
		return distance == 0 || distance <= maxDistanceDelta ? target : current + delta * (maxDistanceDelta / distance);
	}

	public static bool operator ==(Vector3 a, Vector3 b) => (a - b).SqrMagnitude < 1e-10f;
	public static bool operator !=(Vector3 a, Vector3 b) => !(a == b);
	public readonly bool Equals(Vector3 other) => X.Equals(other.X) && Y.Equals(other.Y) && Z.Equals(other.Z);
	public override readonly bool Equals(object? obj) => obj is Vector3 other && Equals(other);
	public override readonly int GetHashCode() => HashCode.Combine(X, Y, Z);

	public static Vector3 Cross(Vector3 a, Vector3 b) =>
		new(a.Y * b.Z - a.Z * b.Y, a.Z * b.X - a.X * b.Z, a.X * b.Y - a.Y * b.X);

	public static float Angle(Vector3 from, Vector3 to)
	{
		float denominator = MathF.Sqrt(from.SqrMagnitude * to.SqrMagnitude);
		return denominator < 1e-15f ? 0 : MathF.Acos(Mathf.Clamp(Dot(from, to) / denominator, -1, 1)) * Mathf.Rad2Deg;
	}

	public static Vector3 ProjectOnPlane(Vector3 vector, Vector3 normal)
	{
		float lengthSquared = normal.SqrMagnitude;
		return lengthSquared == 0 ? vector : vector - normal * (Dot(vector, normal) / lengthSquared);
	}

	public static Vector3 ClampMagnitude(Vector3 value, float maxLength) =>
		value.SqrMagnitude > maxLength * maxLength ? value.Normalized * maxLength : value;
}

[WireValue]
public struct Vector4 : IEquatable<Vector4>
{
	public float X;
	public float Y;
	public float Z;
	public float W;
	public Vector4(float x, float y, float z, float w) { X = x; Y = y; Z = z; W = w; }

	public static Vector4 Zero => default;
	public static Vector4 One => new(1, 1, 1, 1);

	[System.Text.Json.Serialization.JsonIgnore]
	public readonly float SqrMagnitude => Dot(this, this);
	[System.Text.Json.Serialization.JsonIgnore]
	public readonly float Magnitude => MathF.Sqrt(SqrMagnitude);
	[System.Text.Json.Serialization.JsonIgnore]
	public readonly Vector4 Normalized
	{
		get
		{
			float length = Magnitude;
			return length > 1e-5f ? this / length : Zero;
		}
	}

	public void Normalize() => this = Normalized;
	public static Vector4 operator +(Vector4 a, Vector4 b) => new(a.X + b.X, a.Y + b.Y, a.Z + b.Z, a.W + b.W);
	public static Vector4 operator -(Vector4 a, Vector4 b) => new(a.X - b.X, a.Y - b.Y, a.Z - b.Z, a.W - b.W);
	public static Vector4 operator -(Vector4 v) => new(-v.X, -v.Y, -v.Z, -v.W);
	public static Vector4 operator *(Vector4 v, float k) => new(v.X * k, v.Y * k, v.Z * k, v.W * k);
	public static Vector4 operator *(float k, Vector4 v) => v * k;
	public static Vector4 operator /(Vector4 v, float k) => new(v.X / k, v.Y / k, v.Z / k, v.W / k);
	public static float Dot(Vector4 a, Vector4 b) => a.X * b.X + a.Y * b.Y + a.Z * b.Z + a.W * b.W;
	public static Vector4 Scale(Vector4 a, Vector4 b) => new(a.X * b.X, a.Y * b.Y, a.Z * b.Z, a.W * b.W);
	public static float Distance(Vector4 a, Vector4 b) => (a - b).Magnitude;
	public static Vector4 Lerp(Vector4 a, Vector4 b, float t) => LerpUnclamped(a, b, Mathf.Clamp01(t));
	public static Vector4 LerpUnclamped(Vector4 a, Vector4 b, float t) => a + (b - a) * t;

	public static Vector4 MoveTowards(Vector4 current, Vector4 target, float maxDistanceDelta)
	{
		Vector4 delta = target - current;
		float distance = delta.Magnitude;
		return distance == 0 || distance <= maxDistanceDelta ? target : current + delta * (maxDistanceDelta / distance);
	}

	public static bool operator ==(Vector4 a, Vector4 b) => (a - b).SqrMagnitude < 1e-10f;
	public static bool operator !=(Vector4 a, Vector4 b) => !(a == b);
	public readonly bool Equals(Vector4 other) => X.Equals(other.X) && Y.Equals(other.Y) && Z.Equals(other.Z) && W.Equals(other.W);
	public override readonly bool Equals(object? obj) => obj is Vector4 other && Equals(other);
	public override readonly int GetHashCode() => HashCode.Combine(X, Y, Z, W);
}

[WireValue]
public partial struct Quaternion
{
	public float X;
	public float Y;
	public float Z;
	public float W;
	public Quaternion(float x, float y, float z, float w) { X = x; Y = y; Z = z; W = w; }
}

[WireValue]
public struct Color
{
	public float R;
	public float G;
	public float B;
	public float A;
	public Color(float r, float g, float b, float a = 1.0f) { R = r; G = g; B = b; A = a; }
	public Color ToLinear() => new(MathF.Pow(MathF.Max(R, 0), 2.2f), MathF.Pow(MathF.Max(G, 0), 2.2f), MathF.Pow(MathF.Max(B, 0), 2.2f), A);
}

// Column-major storage, column-vector multiplication, matching the native Mat4 contract.
[WireValue]
public partial struct Matrix4x4
{
	public float M00;
	public float M10;
	public float M20;
	public float M30;
	public float M01;
	public float M11;
	public float M21;
	public float M31;
	public float M02;
	public float M12;
	public float M22;
	public float M32;
	public float M03;
	public float M13;
	public float M23;
	public float M33;

	public Matrix4x4(ReadOnlySpan<float> columnMajorValues)
	{
		if (columnMajorValues.Length != 16) throw new ArgumentException("A matrix requires sixteen column-major values.", nameof(columnMajorValues));
		this = default;
		for (int column = 0; column < 4; ++column)
			for (int row = 0; row < 4; ++row) this[row, column] = columnMajorValues[column * 4 + row];
	}

	public static Matrix4x4 Identity => new() { M00 = 1, M11 = 1, M22 = 1, M33 = 1 };

	public float this[int row, int column]
	{
		readonly get
		{
			if ((uint)row >= 4 || (uint)column >= 4) throw new ArgumentOutOfRangeException(nameof(row));
			return (column * 4 + row) switch
			{
				0 => M00, 1 => M10, 2 => M20, 3 => M30,
				4 => M01, 5 => M11, 6 => M21, 7 => M31,
				8 => M02, 9 => M12, 10 => M22, 11 => M32,
				12 => M03, 13 => M13, 14 => M23, 15 => M33,
				_ => throw new ArgumentOutOfRangeException(nameof(row))
			};
		}
		set
		{
			if ((uint)row >= 4 || (uint)column >= 4) throw new ArgumentOutOfRangeException(nameof(row));
			switch (column * 4 + row)
			{
				case 0: M00 = value; break; case 1: M10 = value; break; case 2: M20 = value; break; case 3: M30 = value; break;
				case 4: M01 = value; break; case 5: M11 = value; break; case 6: M21 = value; break; case 7: M31 = value; break;
				case 8: M02 = value; break; case 9: M12 = value; break; case 10: M22 = value; break; case 11: M32 = value; break;
				case 12: M03 = value; break; case 13: M13 = value; break; case 14: M23 = value; break; case 15: M33 = value; break;
			}
		}
	}

	public static Matrix4x4 Translation(Vector3 position)
	{
		Matrix4x4 result = Identity;
		result.M03 = position.X;
		result.M13 = position.Y;
		result.M23 = position.Z;
		return result;
	}

	public static Matrix4x4 operator *(Matrix4x4 left, Matrix4x4 right) =>
		FromRowMatrix(right.AsRowMatrix() * left.AsRowMatrix());

	public readonly Vector3 MultiplyPoint3x4(Vector3 value) => new(
		M00 * value.X + M01 * value.Y + M02 * value.Z + M03,
		M10 * value.X + M11 * value.Y + M12 * value.Z + M13,
		M20 * value.X + M21 * value.Y + M22 * value.Z + M23);
}
