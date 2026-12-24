using System;
using Numerics = System.Numerics;

namespace Ursa;

public partial struct Matrix4x4
{
	// Numerics uses row vectors. Its rows are the columns of an Ursa matrix.
	private readonly Numerics.Matrix4x4 AsRowMatrix() => new(
		M00, M10, M20, M30, M01, M11, M21, M31,
		M02, M12, M22, M32, M03, M13, M23, M33);

	private static Matrix4x4 FromRowMatrix(Numerics.Matrix4x4 m) => new([
		m.M11, m.M12, m.M13, m.M14, m.M21, m.M22, m.M23, m.M24,
		m.M31, m.M32, m.M33, m.M34, m.M41, m.M42, m.M43, m.M44]);

	public static Matrix4x4 Scale(Vector3 scale) => new() { M00 = scale.X, M11 = scale.Y, M22 = scale.Z, M33 = 1 };

	public static Matrix4x4 Rotation(Quaternion rotation)
	{
		Quaternion q = rotation.Normalized;
		return FromRowMatrix(Numerics.Matrix4x4.CreateFromQuaternion(new(q.X, q.Y, q.Z, q.W)));
	}

	public static Matrix4x4 TRS(Vector3 position, Quaternion rotation, Vector3 scale)
	{
		Matrix4x4 result = Rotation(rotation);
		result.M00 *= scale.X; result.M10 *= scale.X; result.M20 *= scale.X;
		result.M01 *= scale.Y; result.M11 *= scale.Y; result.M21 *= scale.Y;
		result.M02 *= scale.Z; result.M12 *= scale.Z; result.M22 *= scale.Z;
		result.M03 = position.X;
		result.M13 = position.Y;
		result.M23 = position.Z;
		return result;
	}

	public readonly Vector3 MultiplyVector(Vector3 v) => new(
		M00 * v.X + M01 * v.Y + M02 * v.Z,
		M10 * v.X + M11 * v.Y + M12 * v.Z,
		M20 * v.X + M21 * v.Y + M22 * v.Z);

	public static Vector4 operator *(Matrix4x4 m, Vector4 v) => new(
		m.M00 * v.X + m.M01 * v.Y + m.M02 * v.Z + m.M03 * v.W,
		m.M10 * v.X + m.M11 * v.Y + m.M12 * v.Z + m.M13 * v.W,
		m.M20 * v.X + m.M21 * v.Y + m.M22 * v.Z + m.M23 * v.W,
		m.M30 * v.X + m.M31 * v.Y + m.M32 * v.Z + m.M33 * v.W);

	public readonly Vector3 MultiplyPoint(Vector3 v)
	{
		Vector4 p = this * new Vector4(v.X, v.Y, v.Z, 1);
		return new Vector3(p.X, p.Y, p.Z) / p.W;
	}

	public readonly bool TryInverse(out Matrix4x4 inverse)
	{
		inverse = default;
		Numerics.Matrix4x4 m = AsRowMatrix();
		// Match native Mat4::InverseAffine when transforming world positions.
		if (M30 == 0 && M31 == 0 && M32 == 0 && M33 == 1 && MathF.Abs(m.GetDeterminant()) <= 1e-6f)
			return false;
		if (!Numerics.Matrix4x4.Invert(m, out var result)) return false;
		Matrix4x4 candidate = FromRowMatrix(result);
		for (int column = 0; column < 4; ++column)
			for (int row = 0; row < 4; ++row)
				if (!float.IsFinite(candidate[row, column])) return false;
		inverse = candidate;
		return true;
	}

	[System.Text.Json.Serialization.JsonIgnore]
	public readonly Matrix4x4 Inverse => TryInverse(out var inverse)
		? inverse : throw new InvalidOperationException("Matrix is not invertible.");
}
