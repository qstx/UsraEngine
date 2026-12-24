using System;

namespace Ursa;

public static class Mathf
{
	public const float PI = MathF.PI;
	public const float Deg2Rad = PI / 180f;
	public const float Rad2Deg = 180f / PI;

	public static float Abs(float value) => MathF.Abs(value);
	public static float Min(float a, float b) => MathF.Min(a, b);
	public static float Max(float a, float b) => MathF.Max(a, b);
	public static float Sqrt(float value) => MathF.Sqrt(value);
	public static float Pow(float value, float power) => MathF.Pow(value, power);
	public static float Sin(float radians) => MathF.Sin(radians);
	public static float Cos(float radians) => MathF.Cos(radians);
	public static float Tan(float radians) => MathF.Tan(radians);
	public static float Atan2(float y, float x) => MathF.Atan2(y, x);
	public static float Asin(float value) => MathF.Asin(value);
	public static float Acos(float value) => MathF.Acos(value);
	public static int FloorToInt(float value) => (int)MathF.Floor(value);
	public static int CeilToInt(float value) => (int)MathF.Ceiling(value);
	public static int RoundToInt(float value) => (int)MathF.Round(value);
	public static int Clamp(int value, int min, int max) => Math.Clamp(value, min, max);
	public static float Clamp(float value, float min, float max) => Math.Clamp(value, min, max);
	public static float Clamp01(float value) => Clamp(value, 0, 1);
	public static float Lerp(float a, float b, float t) => LerpUnclamped(a, b, Clamp01(t));
	public static float LerpUnclamped(float a, float b, float t) => a + (b - a) * t;
	public static float InverseLerp(float a, float b, float value) => a == b ? 0 : Clamp01((value - a) / (b - a));

	public static float MoveTowards(float current, float target, float maxDelta)
	{
		float delta = target - current;
		return Abs(delta) <= maxDelta ? target : current + (delta < 0 ? -maxDelta : maxDelta);
	}

	public static float Repeat(float value, float length) => Clamp(value - MathF.Floor(value / length) * length, 0, length);

	public static float DeltaAngle(float current, float target)
	{
		float delta = Repeat(target - current, 360);
		return delta > 180 ? delta - 360 : delta;
	}

	public static float LerpAngle(float a, float b, float t) => a + DeltaAngle(a, b) * Clamp01(t);

	public static bool Approximately(float a, float b) =>
		Abs(a - b) < Max(1e-6f * Max(Abs(a), Abs(b)), 8 * float.Epsilon);
}
