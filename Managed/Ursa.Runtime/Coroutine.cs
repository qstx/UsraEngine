using System;
using System.Collections;
using System.Collections.Generic;

namespace Ursa;

public sealed class WaitForSeconds
{
	internal readonly float Seconds;

	public WaitForSeconds(float seconds)
	{
		if (!float.IsFinite(seconds) || seconds < 0) throw new ArgumentOutOfRangeException(nameof(seconds));
		Seconds = seconds;
	}
}

public sealed class WaitForSecondsRealtime
{
	internal readonly float Seconds;

	public WaitForSecondsRealtime(float seconds)
	{
		if (!float.IsFinite(seconds) || seconds < 0) throw new ArgumentOutOfRangeException(nameof(seconds));
		Seconds = seconds;
	}
}

public sealed class WaitForFixedUpdate { }

public sealed class WaitUntil(Func<bool> predicate)
{
	internal readonly Func<bool> Predicate = predicate ?? throw new ArgumentNullException(nameof(predicate));
}

public sealed class WaitWhile(Func<bool> predicate)
{
	internal readonly Func<bool> Predicate = predicate ?? throw new ArgumentNullException(nameof(predicate));
}

public sealed class Coroutine
{
	private readonly Stack<IEnumerator> stack = new();
	private object? waiting;
	private double remaining;
	private ulong yieldedFrame;
	private double yieldedFixedTime;
	private bool running;
	public bool IsRunning => stack.Count != 0 && !cancelled;
	private bool cancelled;

	internal Coroutine(IEnumerator root) => stack.Push(root);

	internal bool Owns(IEnumerator iterator)
	{
		foreach (var current in stack)
			if (ReferenceEquals(current, iterator)) return true;
		return false;
	}

	internal void Advance(TimeState time, bool fixedStep, bool initial = false)
	{
		if (!IsRunning || running) return;
		running = true;
		try
		{
			if (!initial && !Ready(time, fixedStep)) return;
			waiting = null;
			while (IsRunning)
			{
				IEnumerator iterator = stack.Peek();
				if (!iterator.MoveNext())
				{
					(stack.Pop() as IDisposable)?.Dispose();
					continue;
				}
				if (cancelled) break;
				object? yielded = iterator.Current;
				if (yielded is IEnumerator nested)
				{
					if (Owns(nested)) throw new InvalidOperationException("Coroutine cannot yield an active ancestor.");
					stack.Push(nested);
					continue;
				}
				if (ReferenceEquals(yielded, this)) throw new InvalidOperationException("Coroutine cannot wait for itself.");
				remaining = yielded switch
				{
					WaitForSeconds wait => wait.Seconds,
					WaitForSecondsRealtime real => real.Seconds,
					_ => 0
				};
				waiting = yielded;
				yieldedFrame = time.FrameCount;
				yieldedFixedTime = time.FixedElapsedTime;
				break;
			}
		}
		catch
		{
			cancelled = true;
			throw;
		}
		finally
		{
			running = false;
			if (cancelled) DisposeStack();
		}
	}

	private bool Ready(TimeState time, bool fixedStep)
	{
		if (waiting is WaitForFixedUpdate) return fixedStep && time.FixedElapsedTime > yieldedFixedTime;
		if (fixedStep || time.FrameCount <= yieldedFrame) return false;
		switch (waiting)
		{
			case WaitForSeconds:
				remaining -= time.DeltaTime;
				return remaining <= 0;
			case WaitForSecondsRealtime:
				remaining -= time.UnscaledDeltaTime;
				return remaining <= 0;
			case WaitUntil until: return until.Predicate();
			case WaitWhile loop: return !loop.Predicate();
			case Coroutine child: return !child.IsRunning;
			default: return true;
		}
	}

	internal void Cancel()
	{
		cancelled = true;
		// A running iterator may stop itself. Dispose only after MoveNext has returned.
		if (!running) DisposeStack();
	}

	private void DisposeStack()
	{
		waiting = null;
		while (stack.TryPop(out var iterator))
		{
			try { (iterator as IDisposable)?.Dispose(); }
			catch (Exception error) { Report(error); }
		}
	}

	internal static void Report(Exception error)
	{
		try { Debug.LogError(error.ToString()); }
		catch (Exception) { Console.Error.WriteLine(error); }
	}
}

public abstract partial class Behaviour
{
	private List<Coroutine>? coroutines;
	private bool closingCoroutines;

	public Coroutine StartCoroutine(IEnumerator routine)
	{
		ArgumentNullException.ThrowIfNull(routine);
		if (closingCoroutines || !GameObject.ActiveInHierarchy)
			throw new InvalidOperationException("Coroutine requires an active GameObject.");
		var time = NativeRuntimeBindings.GetTime();
		var tasks = coroutines ??= new();
		if (tasks.Exists(task => task.Owns(routine)))
			throw new InvalidOperationException("This iterator is already running.");
		if (tasks.Count == 0) NativeRuntimeBindings.TrackCoroutines(NativeHandle, true);
		var coroutine = new Coroutine(routine);
		tasks.Add(coroutine);
		try { coroutine.Advance(time, false, initial: true); }
		finally { if (!coroutine.IsRunning) tasks.Remove(coroutine); }
		return coroutine;
	}

	public void StopCoroutine(Coroutine coroutine)
	{
		ArgumentNullException.ThrowIfNull(coroutine);
		if (coroutines?.Remove(coroutine) == true) coroutine.Cancel();
	}

	public void StopCoroutine(IEnumerator routine)
	{
		ArgumentNullException.ThrowIfNull(routine);
		var task = coroutines?.Find(item => item.Owns(routine));
		if (task != null) StopCoroutine(task);
	}

	public void StopAllCoroutines()
	{
		var tasks = coroutines;
		coroutines = null;
		if (tasks == null) return;
		foreach (var task in tasks) task.Cancel();
	}

	internal void CloseCoroutines()
	{
		closingCoroutines = true;
		StopAllCoroutines();
	}

	internal void ResumeCoroutines(bool fixedStep)
	{
		if (coroutines is { Count: > 0 } tasks)
		{
			var time = NativeRuntimeBindings.GetTime();
			// A callback can start, stop or replace tasks. A new iterator already ran to its first yield.
			int count = tasks.Count;
			var snapshot = count > 1 ? tasks.ToArray() : null;
			bool first = true;
			for (int i = 0; i < count; ++i)
			{
				var task = snapshot == null ? tasks[0] : snapshot[i];
				if (!task.IsRunning) continue;
				if (!first && !NativeRuntimeBindings.CanResumeCoroutines(NativeHandle))
				{
					// The native owner may already be gone. Scene removal releases its registration.
					StopAllCoroutines();
					return;
				}
				first = false;
				try { task.Advance(time, fixedStep); }
				catch (Exception error) { Coroutine.Report(error); }
				if (!task.IsRunning) tasks.Remove(task);
			}
		}
		if (coroutines is not { Count: > 0 }) NativeRuntimeBindings.TrackCoroutines(NativeHandle, false);
	}
}
