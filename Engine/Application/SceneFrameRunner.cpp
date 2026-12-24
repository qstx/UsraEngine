#include <Core/Types.hpp>
#include <Core/Profiler.hpp>
#include <Core/Memory/LinearAllocator.hpp>
#include <Application/SceneFrameRunner.hpp>
#include <cmath>

namespace Ursa
{
GameCursor::~GameCursor()
{
	Release();
}

void GameCursor::Release()
{
	if (auto window = owner.lock())
	{
		window->SetCursorCaptured(false);
	}
	owner.reset();
}

void GameCursor::Lock(Window& window)
{
	if (owner.lock().get() != &window)
	{
		Release();
		if (window.CursorCaptured())
		{
			return;
		}
		owner = window.weak_from_this();
	}
	window.SetCursorCaptured(true);
}

bool GameCursor::Locked() const
{
	const auto window = owner.lock();
	return window && window->CursorCaptured();
}

Result<void> SceneFrameRunner::ConfigureFixedStep(Float32 seconds, UInt32 maxSteps)
{
	return scheduler.Configure(seconds, maxSteps);
}

Result<void> SceneFrameRunner::Tick(Scene& scene, Float32 elapsed, Window* window, FrameInput input)
{
	return RunFrame(scene, elapsed, window, input, nullptr, {}, {}, true);
}

Result<void> SceneFrameRunner::TickGui(Scene& scene, Float32 elapsed, Window* window, FrameInput input,
                                       Gui::Session& gui, const Vector<Gui::Event>& events, Gui::Point viewport,
                                       bool simulate)
{
	return RunFrame(scene, elapsed, window, input, &gui, events, viewport, simulate);
}

Result<void> SceneFrameRunner::RunFrame(Scene& scene, Float32 elapsed, Window* window, FrameInput input,
                                        Gui::Session* gui, const Vector<Gui::Event>& events, Gui::Point viewport,
                                        bool simulate)
{
	URSA_PROFILE_SCOPE("SceneFrameRunner.Tick");
	Memory::TemporaryScope frameMemory;
	// Sample once so a callback cannot change the timing of later phases in the same frame.
	const Float32 scale = scene.TimeScale();
	const Float32 unscaledDelta = simulate && std::isfinite(elapsed) && elapsed > 0 ? elapsed : 0.f;
	const FrameSchedule schedule =
	    simulate ? scheduler.Advance(unscaledDelta * scale) : FrameSchedule{0, 0, fixedElapsedSeconds};
	unscaledSeconds += unscaledDelta;
	fixedElapsedSeconds = schedule.fixedElapsedSeconds;
	elapsedSeconds += schedule.deltaSeconds;
	const UInt64 currentFrame = simulate ? ++frameIndex : frameIndex;
	const bool active = input.focused && simulate;
	if (!active || waitingForFocus)
	{
		SynchronizeInput(input);
		waitingForFocus = !active;
	}
	if (!active)
	{
		input = {};
		input.focused = false;
	}
	if (active && viewport.y > 0)
	{
		// Gameplay uses a bottom-left origin. GUI events retain their top-left origin.
		input.mouseY = viewport.y - input.mouseY;
	}

	FrameContext context;
	context.deltaSeconds = schedule.deltaSeconds;
	context.unscaledDeltaSeconds = unscaledDelta;
	context.fixedDeltaSeconds = scheduler.FixedSeconds();
	context.elapsedSeconds = elapsedSeconds;
	context.unscaledSeconds = unscaledSeconds;
	context.fixedElapsedSeconds = schedule.fixedElapsedSeconds;
	context.frameIndex = currentFrame;
	context.window = window;
	context.input.focused = active;
	context.input.pointerActive = input.pointerActive;
	context.gui = gui;
	context.cursor = &cursor;

	scene.BeginFrame(schedule.deltaSeconds);
	const auto cycle = [&](Gui::Event event) -> Result<void>
	{
		auto snapshot = scene.PrepareGuiCycle(context);
		if (!snapshot)
		{
			return Result<void>::Failure(snapshot.error);
		}
		gui->BeginEvent({Gui::EventType::Layout}, viewport);
		auto result = scene.DispatchGui(context, snapshot.value);
		gui->EndEvent();
		if (result && !gui->Exited())
		{
			gui->BeginEvent(std::move(event), viewport);
			result = scene.DispatchGui(context, snapshot.value);
			gui->EndEvent();
		}
		auto committed = scene.CommitChanges();
		return result ? committed : result;
	};
	if (gui)
	{
		for (const auto& event : events)
		{
			Result<void> result;
			if (event.type == Gui::EventType::KeyDown && !event.commandName.empty() && gui->HasTextFocus())
			{
				Gui::Event command = event;
				command.type = Gui::EventType::ValidateCommand;
				result = cycle(command);
				if (result && gui->LastEventType() == Gui::EventType::Used)
				{
					command.type = Gui::EventType::ExecuteCommand;
					result = cycle(std::move(command));
				}
				else if (result)
				{
					result = cycle(event);
				}
			}
			else
			{
				result = cycle(event);
			}
			if (!result)
			{
				return result;
			}
			const bool used = gui->Exited() || gui->LastEventType() == Gui::EventType::Used;
			const Size key = static_cast<Size>(event.key);
			if ((event.rawType == Gui::EventType::KeyDown || event.type == Gui::EventType::KeyDown ||
			     event.type == Gui::EventType::KeyUp) &&
			    event.key != Key::Unknown && key < suppressedKeys.size())
			{
				if (used || gui->HasTextFocus())
				{
					suppressedKeys[key] = true;
				}
				else if (active)
				{
					// Ignore repeat events, but retain taps completed between physical polls.
					const bool down = event.type == Gui::EventType::KeyDown;
					input.keyPressed[key] |= down && (!previousInput.keys[key] || input.keyReleased[key]);
					input.keyReleased[key] |= !down && (previousInput.keys[key] || input.keyPressed[key]);
				}
			}
			if (event.type == Gui::EventType::MouseDown || event.type == Gui::EventType::MouseUp ||
			    event.type == Gui::EventType::MouseDrag)
			{
				if (event.button >= 0 && event.button < 4)
				{
					const auto button = static_cast<Size>(event.button);
					if (used || gui->HasPointerCapture())
					{
						suppressedButtons[button] = true;
					}
					else if (active && input.pointerActive)
					{
						// A full click can fit between two physical polls.
						input.mousePressed[button] |= event.type == Gui::EventType::MouseDown;
						input.mouseReleased[button] |=
						    event.type == Gui::EventType::MouseUp &&
						    (previousInput.mouseButtons[button] || input.mousePressed[button]);
					}
				}
			}
			if (event.type == Gui::EventType::MouseMove && used)
			{
				input.pointerConsumed = true;
			}
			if (event.type == Gui::EventType::ScrollWheel)
			{
				input.scrollConsumed |= used;
				if (!used && active && input.pointerActive)
				{
					input.scrollX += event.delta.x;
					input.scrollY += event.delta.y;
				}
			}
		}
	}
	for (Size index = 0; index < input.keys.size(); ++index)
	{
		const bool physical = input.keys[index];
		if (gui && gui->HasTextFocus() && physical)
		{
			suppressedKeys[index] = true;
		}
		if (suppressedKeys[index])
		{
			input.keys[index] = previousInput.keys[index] = false;
			input.keyPressed[index] = input.keyReleased[index] = false;
			input.consumedKeys[index] = true;
			if (!physical)
			{
				suppressedKeys[index] = false;
			}
		}
		input.keyPressed[index] |= input.keys[index] && !previousInput.keys[index];
		input.keyReleased[index] |= !input.keys[index] && previousInput.keys[index];
	}
	for (Size index = 0; index < input.mouseButtons.size(); ++index)
	{
		const bool physical = input.mouseButtons[index];
		if (!input.pointerActive || (gui && gui->HasPointerCapture() && physical))
		{
			suppressedButtons[index] = true;
		}
		if (suppressedButtons[index])
		{
			input.mouseButtons[index] = previousInput.mouseButtons[index] = false;
			input.mousePressed[index] = input.mouseReleased[index] = false;
			input.consumedButtons[index] = input.pointerConsumed = true;
			if (!physical)
			{
				suppressedButtons[index] = false;
			}
		}
		input.mousePressed[index] |= input.mouseButtons[index] && !previousInput.mouseButtons[index];
		input.mouseReleased[index] |= !input.mouseButtons[index] && previousInput.mouseButtons[index];
	}
	const bool locked = cursor.Locked();
	const bool trackPointer = active && !input.pointerConsumed && !(gui && gui->HasPointerCapture());
	if (trackPointer && pointerReady && previousLock == locked)
	{
		input.deltaX = input.mouseX - previousInput.mouseX;
		input.deltaY = input.mouseY - previousInput.mouseY;
	}
	pointerReady = trackPointer;
	previousLock = locked;
	previousInput = input;
	if (locked)
	{
		input.mouseX = viewport.x * 0.5f;
		input.mouseY = viewport.y * 0.5f;
	}
	context.input = input;
	if (simulate)
	{
		for (UInt32 step = 0; step < schedule.fixedSteps; ++step)
		{
			URSA_PROFILE_SCOPE("Scene.FixedUpdate");
			FrameContext fixedContext = context;
			if (step > 0)
			{
				auto& held = fixedContext.input;
				held.keyPressed = held.keyReleased = {};
				held.mousePressed = held.mouseReleased = {};
				held.deltaX = held.deltaY = held.scrollX = held.scrollY = 0;
			}
			fixedContext.deltaSeconds = scheduler.FixedSeconds();
			fixedContext.unscaledDeltaSeconds = scheduler.FixedSeconds() / scale;
			fixedContext.elapsedSeconds =
			    schedule.fixedElapsedSeconds -
			    static_cast<Float64>(schedule.fixedSteps - step - 1) * scheduler.FixedSeconds();
			fixedContext.fixedElapsedSeconds = fixedContext.elapsedSeconds;
			auto fixed = scene.FixedUpdate(fixedContext);
			if (!fixed)
			{
				return fixed;
			}
		}
		{
			URSA_PROFILE_SCOPE("Scene.Update");
			auto updated = scene.Update(context);
			if (!updated)
			{
				return updated;
			}
		}
		{
			URSA_PROFILE_SCOPE("Scene.LateUpdate");
			auto late = scene.LateUpdate(context);
			if (!late)
			{
				return late;
			}
		}
	}
	return gui ? cycle({Gui::EventType::Repaint}) : Result<void>{};
}

void SceneFrameRunner::Reset()
{
	cursor.Release();
	pointerReady = waitingForFocus = false;
	scheduler.Reset();
	previousInput = {};
	frameIndex = 0;
	elapsedSeconds = 0.0;
	unscaledSeconds = 0.0;
	fixedElapsedSeconds = 0.0;
	suppressedKeys = {};
	suppressedButtons = {};
}

void SceneFrameRunner::ResetAccumulator()
{
	pointerReady = false;
	scheduler.ResetAccumulator();
	previousInput = {};
}

void SceneFrameRunner::SynchronizeInput(const FrameInput& physical)
{
	cursor.Release();
	pointerReady = false;
	previousInput = physical;
	for (Size i = 0; i < suppressedKeys.size(); ++i)
	{
		suppressedKeys[i] = physical.keys[i];
	}
	for (Size i = 0; i < suppressedButtons.size(); ++i)
	{
		suppressedButtons[i] = physical.mouseButtons[i];
	}
}

FrameContext SceneFrameRunner::CurrentContext(Window* window, FrameInput input) const
{
	FrameContext context;
	context.fixedDeltaSeconds = scheduler.FixedSeconds();
	context.elapsedSeconds = elapsedSeconds;
	context.unscaledSeconds = unscaledSeconds;
	context.fixedElapsedSeconds = fixedElapsedSeconds;
	context.frameIndex = frameIndex;
	context.window = window;
	context.input = input;
	return context;
}
} // namespace Ursa
