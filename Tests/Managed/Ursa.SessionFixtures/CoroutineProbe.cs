using System;
using System.Collections;
using Ursa;

namespace Ursa.SessionFixtures;

public sealed class CoroutineProbe : Behaviour
{
	private int steps;
	private int fixedResumes;
	private int cancelled;
	private ulong update;
	private ulong late;
	private bool nested;
	private bool joined;
	private bool scaled;
	private bool real;
	private bool predicate;
	private bool failed;
	private Coroutine? self;

	public override void FixedUpdate() => ++steps;

	public override void Update()
	{
		update = Time.FrameCount;
		if (update == 1)
		{
			var task = StartCoroutine(Cancelled());
			StopCoroutine(task);
			var iterator = Cancelled();
			StartCoroutine(iterator);
			StopCoroutine(iterator);
			StartCoroutine(Cancelled());
			StopAllCoroutines();
			self = StartCoroutine(SelfCancel());
			StartCoroutine(Scaled());
			StartCoroutine(Realtime());
			StartCoroutine(Fixed());
			StartCoroutine(Parent());
			StartCoroutine(Predicates());
			if (cancelled == 3 && !task.IsRunning && nested) GameObject.Name = "Started";
			Time.TimeScale = 0;
		}
		if (update == 3) Time.TimeScale = 1;
	}

	public override void LateUpdate()
	{
		late = Time.FrameCount;
		if (late == 3 && real && !scaled && steps == 1 && fixedResumes == 0 && !failed &&
			cancelled == 4 && self?.IsRunning == false && joined && predicate)
			GameObject.Name = "Paused";
		if (late == 4 && steps == 3 && fixedResumes == 2 && scaled && !failed)
			GameObject.Name = "Completed";
	}

	private IEnumerator Cancelled()
	{
		try { yield return null; failed = true; }
		finally { ++cancelled; }
	}

	private IEnumerator SelfCancel()
	{
		try
		{
			yield return null;
			StopCoroutine(self!);
			yield return null;
			failed = true;
		}
		finally { ++cancelled; }
	}

	private IEnumerator Scaled()
	{
		yield return new WaitForSeconds(0.04f);
		scaled = true;
		if (update != 4) failed = true;
	}

	private IEnumerator Realtime()
	{
		yield return new WaitForSecondsRealtime(0.04f);
		real = true;
		if (update != 3) failed = true;
	}

	private IEnumerator Fixed()
	{
		for (int target = 2; target <= 3; ++target)
		{
			yield return new WaitForFixedUpdate();
			if (steps != target || update != 3 || Time.DeltaTime != Time.FixedDeltaTime) failed = true;
			++fixedResumes;
		}
	}

	private IEnumerator Child()
	{
		nested = true;
		yield return null;
		if (update != 2 || late != 1) failed = true;
	}

	private IEnumerator Nested()
	{
		yield return Child();
		if (update != 2) failed = true;
	}

	private IEnumerator Parent()
	{
		yield return StartCoroutine(Nested());
		joined = update == 3;
	}

	private IEnumerator Predicates()
	{
		yield return new WaitUntil(() => update >= 2);
		yield return new WaitWhile(() => update < 3);
		predicate = update == 3;
	}
}

public sealed class CoroutineLifetimeProbe : Behaviour
{
	private static int disposed;
	private static int resumed;

	public override void Start()
	{
		if (GameObject.Name == "Check")
		{
			GameObject.Name = $"{disposed}/{resumed}";
			return;
		}
		if (GameObject.Name == "Destroy") StartCoroutine(DestroyOwner());
		StartCoroutine(Observe());
		if (GameObject.Name == "Disabled") Enabled = false;
	}

	private IEnumerator DestroyOwner()
	{
		yield return null;
		GameObject.Destroy();
	}

	private IEnumerator Observe()
	{
		bool disabled = GameObject.Name == "Disabled";
		try
		{
			yield return null;
			if (disabled) GameObject.Name = "Continued";
			else ++resumed;
			yield return new WaitForSeconds(100);
		}
		finally { ++disposed; }
	}
}
