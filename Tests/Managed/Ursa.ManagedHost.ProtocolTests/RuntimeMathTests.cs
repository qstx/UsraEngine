using System;
using Ursa;

internal static unsafe partial class Program
{
	private static void ExpectNear(Vector3 actual, Vector3 expected, string label)
	{
		Expect(Vector3.Distance(actual, expected) <= 1e-4f,
			$"{label}: expected ({expected.X},{expected.Y},{expected.Z}), got ({actual.X},{actual.Y},{actual.Z})");
	}

	private static void TestRuntimeMath()
	{
		Expect(Vector2.Zero.Normalized == Vector2.Zero && new Vector3(0, 0, 1e-7f).Normalized == Vector3.Zero &&
			Vector4.Zero.Normalized == Vector4.Zero, "Near-zero vectors must normalize safely");
		Expect(new Vector2(3, 4).Normalized == new Vector2(0.6f, 0.8f) &&
			Vector4.Dot(new(1, 2, 3, 4), Vector4.One) == 10, "Vector magnitude or dot product");
		Expect(Vector3.Lerp(Vector3.Zero, Vector3.One, -1) == Vector3.Zero &&
			Vector3.Lerp(Vector3.Zero, Vector3.One, 2) == Vector3.One &&
			Vector3.LerpUnclamped(Vector3.Zero, Vector3.One, 2) == 2 * Vector3.One &&
			Vector3.MoveTowards(Vector3.Zero, Vector3.Right, 2) == Vector3.Right, "Interpolation or overshoot");
		Expect(Mathf.LerpAngle(350, 10, 0.5f) == 360 && Mathf.InverseLerp(8, 4, 5) == 0.75f &&
			Mathf.MoveTowards(1, -5, 2) == -1, "Scalar interpolation");
		ExpectNear(Vector3.Cross(Vector3.Right, Vector3.Up), Vector3.Forward, "Cross product");
		ExpectNear(Vector3.ProjectOnPlane(Vector3.One, 2 * Vector3.Up), new(1, 0, 1), "Ground projection");

		Quaternion yaw = Quaternion.AngleAxis(90, Vector3.Up);
		ExpectNear(yaw * Vector3.Forward, Vector3.Right, "Yaw");
		ExpectNear(Quaternion.RotateTowards(Quaternion.Identity, yaw, -90) * Vector3.Forward,
			Vector3.Left, "Negative turn step");
		ExpectNear(Quaternion.Euler(90, 90, 90) * Vector3.Right, Vector3.Right, "Z-X-Y order");
		Quaternion combined = Quaternion.Euler(23, 61, -37);
		Quaternion explicitOrder = Quaternion.AngleAxis(61, Vector3.Up) *
			Quaternion.AngleAxis(23, Vector3.Right) * Quaternion.AngleAxis(-37, Vector3.Forward);
		ExpectNear(combined * Vector3.One, explicitOrder * Vector3.One, "Composition");
		ExpectNear(Quaternion.Inverse(combined) * (combined * Vector3.Right), Vector3.Right, "Inverse rotation");
		ExpectNear(Quaternion.Slerp(Quaternion.Identity, yaw, 0.5f) * Vector3.Forward,
			new(0.70710678f, 0, 0.70710678f), "Spherical interpolation");
		ExpectNear(Quaternion.LookRotation(Vector3.Up) * Vector3.Forward, Vector3.Up, "Collinear look rotation");
		ExpectNear(Quaternion.LookRotation(Vector3.Zero) * Vector3.Right, Vector3.Right, "Zero look direction");

		Matrix4x4 trs = Matrix4x4.TRS(new(1, 2, 3), yaw, new(2, 3, 4));
		ExpectNear(trs.MultiplyPoint3x4(Vector3.One), new(5, 5, 1), "TRS with non-uniform scale");
		ExpectNear(trs.MultiplyVector(Vector3.One), new(4, 3, -2), "Translation-free vector");
		Matrix4x4 product = Matrix4x4.Translation(new(1, 2, 3)) * Matrix4x4.Rotation(yaw) * Matrix4x4.Scale(new(2, 3, 4));
		ExpectNear(product.MultiplyPoint3x4(Vector3.One), new(5, 5, 1), "Column-vector multiplication order");
		ExpectNear(trs.Inverse.MultiplyPoint(trs.MultiplyPoint(Vector3.One)), Vector3.One, "TRS inverse");
		Expect(!Matrix4x4.Scale(new(1, 0, 1)).TryInverse(out _), "Singular matrix accepted");
		Matrix4x4 projection = Matrix4x4.Identity;
		projection.M32 = 0.5f;
		ExpectNear(projection.MultiplyPoint(new(2, 4, 2)), new(1, 2, 1), "Homogeneous divide");
		ExpectNear(projection.Inverse.MultiplyPoint(new(1, 2, 1)), new(2, 4, 2), "Projective inverse");

		LayerMask layers = LayerMask.GetMask(0, 31, 31);
		int bits = layers;
		Expect(bits == unchecked((int)0x80000001) && layers.Contains(31) && layers.Contains(0) &&
			!layers.Contains(1) && !layers.Contains(32) && !layers.Contains(-1), "Layer mask bit range");
		LayerMask defaults = Physics.DefaultRaycastLayers;
		Expect(defaults.Value == -5 && !defaults.Contains(2) && defaults.Contains(31) &&
			LayerMask.All.Contains(2) && LayerMask.GetMask() == LayerMask.None, "Default raycast mask");
		foreach (int invalid in new[] { -1, 32 })
		{
			try
			{
				_ = LayerMask.FromLayer(invalid);
				throw new InvalidOperationException("Invalid layer wrapped to another bit");
			}
			catch (ArgumentOutOfRangeException) { }
		}

		var box = new Bounds(Vector3.Zero, 2 * Vector3.One);
		var ray = new Ray(new(1, 0, -4), Vector3.Forward * 2);
		Expect(box.IntersectRay(ray, out float distance) && distance == 3 && box.Contains(ray.GetPoint(distance)),
			"Parallel ray at boundary or non-unit direction");
		Expect(!box.IntersectRay(new(new(2, 0, -4), Vector3.Forward)) && !box.IntersectRay(new(ray.Origin, Vector3.Back)) &&
			!box.IntersectRay(default) && box.IntersectRay(new(Vector3.Zero, Vector3.Up), out distance) && distance == 0,
			"Missed, reversed, degenerate or inside ray");
		var empty = new MeshData().Bounds;
		Expect(!empty.Contains(Vector3.Zero) && !empty.Intersects(box) && !empty.IntersectRay(ray), "Empty mesh bounds");
		empty.Encapsulate(Vector3.Right);
		Expect(empty.Min == Vector3.Right && empty.Max == Vector3.Right && empty.Intersects(box), "First point or touching bounds");
	}
}
