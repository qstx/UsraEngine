using System;
using Ursa;

namespace Ursa.SessionFixtures;

public sealed class TimeProbe : Behaviour
{
	private int steps;

	public override void FixedUpdate()
	{
		++steps;
		if (Math.Abs(Time.UnscaledDeltaTime * Time.TimeScale - 0.02f) > 1e-6f ||
			Time.DeltaTime != Time.FixedDeltaTime || Time.ElapsedTime != Time.FixedElapsedTime)
			throw new InvalidOperationException("Invalid fixed clock");
	}

	public override void Update()
	{
		switch (Time.FrameCount)
		{
			case 1:
				Time.TimeScale = 0;
				if (Time.TimeScale != 0 || steps != 1 || Time.DeltaTime != 0.02f)
					throw new InvalidOperationException("Time scale changed an in-flight frame");
				break;
			case 2:
				if (steps == 1 && Time.DeltaTime == 0 && Time.UnscaledDeltaTime == 1 &&
					Math.Abs(Time.UnscaledTime - 1.02) < 1e-6 && Math.Abs(Time.ElapsedTime - 0.02) < 1e-6)
					GameObject.Name = "Paused";
				Time.TimeScale = 0.5f;
				break;
			case 3:
				if (steps == 2 && Time.DeltaTime == 0.02f && Time.UnscaledDeltaTime == 0.04f)
					GameObject.Name = "Slow";
				Time.TimeScale = 1;
				break;
			case 4:
				if (steps == 3 && Math.Abs(Time.ElapsedTime - 0.06) < 1e-6 &&
					Math.Abs(Time.UnscaledTime - 1.08) < 1e-6)
					GameObject.Name = "Resumed";
				break;
		}
	}
}
