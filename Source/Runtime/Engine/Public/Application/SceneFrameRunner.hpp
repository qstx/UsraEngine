#pragma once

#include <Application/FrameScheduler.hpp>
#include <Scene/Scene.hpp>
#include <Gui/GuiSession.hpp>

namespace Ursa
{
class GameCursor final
{
public:
	~GameCursor();
	void Release();
	void Lock(Window& window);
	bool Locked() const;

private:
	std::weak_ptr<Window> owner;
};

class SceneFrameRunner final
{
public:
	Result<void> ConfigureFixedStep(Float32 seconds, UInt32 maxSteps = 5);

	Result<void> Tick(Scene& scene, Float32 elapsedSeconds, Window* window, FrameInput input);

	Result<void> TickGui(Scene& scene, Float32 elapsedSeconds, Window* window, FrameInput input, Gui::Session& gui,
	                     const Vector<Gui::Event>& events, Gui::Point viewport, bool simulate = true);

	void Reset();

	void ResetAccumulator();
	void SynchronizeInput(const FrameInput& physical);
	FrameContext CurrentContext(Window* window = nullptr, FrameInput input = {}) const;

	Float64 ElapsedSeconds() const
	{
		return elapsedSeconds;
	}

	UInt64 FrameIndex() const
	{
		return frameIndex;
	}

private:
	Result<void> RunFrame(Scene& scene, Float32 elapsed, Window* window, FrameInput input, Gui::Session* gui,
	                      const Vector<Gui::Event>& events, Gui::Point viewport, bool simulate);
	FrameScheduler scheduler;
	FrameInput previousInput;
	GameCursor cursor;
	bool pointerReady = false;
	bool previousLock = false;
	bool waitingForFocus = false;
	Array<bool, FrameInput::keyCount> suppressedKeys{};
	Array<bool, 4> suppressedButtons{};
	Float64 fixedElapsedSeconds = 0;
	UInt64 frameIndex = 0;
	Float64 elapsedSeconds = 0.0;
	Float64 unscaledSeconds = 0.0;
};
} // namespace Ursa
