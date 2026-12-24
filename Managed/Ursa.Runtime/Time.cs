namespace Ursa;

public static class Time
{
	public static float TimeScale
	{
		get => NativeRuntimeBindings.GetTime().TimeScale;
		set
		{
			if (!float.IsFinite(value) || value < 0) throw new System.ArgumentOutOfRangeException(nameof(value));
			NativeRuntimeBindings.SetTimeScale(value);
		}
	}

	public static float UnscaledDeltaTime => NativeRuntimeBindings.GetTime().UnscaledDeltaTime;
	public static double UnscaledTime => NativeRuntimeBindings.GetTime().UnscaledTime;
	public static float DeltaTime => NativeRuntimeBindings.GetTime().DeltaTime;
	public static float FixedDeltaTime => NativeRuntimeBindings.GetTime().FixedDeltaTime;
	public static double ElapsedTime => NativeRuntimeBindings.GetTime().ElapsedTime;
	public static double FixedElapsedTime => NativeRuntimeBindings.GetTime().FixedElapsedTime;
	public static ulong FrameCount => NativeRuntimeBindings.GetTime().FrameCount;
}
