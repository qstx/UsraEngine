#include <Application/SceneFrameRunner.hpp>
#include <Application/FrameReplay.hpp>
#include <fstream>
#include <Core/Types.hpp>
#include <Scene/Scene.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
void Expect(bool condition, const char* message)
{
	if (!condition)
	{
		throw std::runtime_error(message);
	}
}

class Trace final : public Ursa::Component
{
public:
	explicit Trace(Ursa::Vector<char>& eventTrace) : events(eventTrace)
	{
	}

	Ursa::Result<void> Update(const Ursa::FrameContext& context) override
	{
		Expect(std::abs(context.deltaSeconds - expectedFrameDelta) < 1e-6f, "Update received the wrong frame delta");
		frameDeltas.push_back(context.deltaSeconds);
		events.push_back('U');
		return {};
	}

	Ursa::Result<void> FixedUpdate(const Ursa::FrameContext& context) override
	{
		Expect(std::abs(context.deltaSeconds - 0.02f) < 1e-6f, "FixedUpdate received the wrong delta");
		Expect(std::abs(context.fixedDeltaSeconds - 0.02f) < 1e-6f, "Fixed step changed");
		Expect(std::abs(context.elapsedSeconds - context.fixedElapsedSeconds) < 1e-8,
		       "FixedUpdate elapsed time did not use the fixed simulation clock");
		fixedTimes.push_back(context.fixedElapsedSeconds);
		fixedPressEdges.push_back(context.input.KeyPressed(Ursa::Key::W));
		fixedReleaseEdges.push_back(context.input.KeyReleased(Ursa::Key::W));
		events.push_back('F');
		return {};
	}

	Ursa::Result<void> LateUpdate(const Ursa::FrameContext&) override
	{
		events.push_back('L');
		return {};
	}

	Ursa::Float32 expectedFrameDelta = 0.0f;
	Ursa::Vector<Ursa::Float32> frameDeltas;
	Ursa::Vector<Ursa::Float64> fixedTimes;
	Ursa::Vector<bool> fixedPressEdges;
	Ursa::Vector<bool> fixedReleaseEdges;

private:
	Ursa::Vector<char>& events;
};

void TestReplayClock()
{
	const auto file = std::filesystem::current_path() / "FrameSchedulerReplay.json";
	const auto open = [&](const nlohmann::json& replay)
	{
		std::ofstream(file) << replay;
		auto result = Ursa::FrameReplay::Open(file);
		std::filesystem::remove(file);
		return result;
	};
	auto recording = nlohmann::json::parse(
	    R"({"format":"UrsaFrameReplay","version":1,"steps":[{"frame":1},{"frame":3,"capture":true}]})");
	auto replay = open(recording);
	Expect(replay && replay.value->HasCaptures() && replay.value->EndFrame() == 3 &&
	           replay.value->FrameDelta() == 1.f / 60.f,
	       "Replay must have a fixed default clock");
	recording["framesPerSecond"] = 30;
	replay = open(recording);
	Expect(replay && replay.value->FrameDelta() == 1.f / 30.f, "Explicit replay rate was ignored");
	Ursa::Scene scene;
	Ursa::SceneFrameRunner runner;
	for (int frame = 0; frame < 30; ++frame)
	{
		Expect(bool(runner.Tick(scene, replay.value->FrameDelta(), nullptr, {})), "Replay tick failed");
	}
	const auto clock = runner.CurrentContext();
	Expect(clock.frameIndex == 30 && std::abs(clock.unscaledSeconds - 1) < 1e-6 &&
	           std::abs(clock.fixedElapsedSeconds - 1) < 1e-6,
	       "Thirty replay frames did not produce one second of game and physics time");
	for (const auto& rate : nlohmann::json::array({0, -1, true, "30"}))
	{
		recording["framesPerSecond"] = rate;
		Expect(!open(recording), "Invalid replay frame rate was accepted");
	}
	recording["framesPerSecond"] = 60;
	recording["steps"][1]["capture"] = "false";
	Expect(!open(recording), "Invalid replay capture was accepted");
	recording["steps"][1] = {{"frame", 1}};
	Expect(!open(recording), "Duplicate replay frame was accepted");
}

void TestTimeScale()
{
	Ursa::Scene scene;
	Ursa::SceneFrameRunner runner;
	Expect(!scene.SetTimeScale(-1) && !scene.SetTimeScale(NAN) && !scene.SetTimeScale(INFINITY) &&
	           scene.TimeScale() == 1,
	       "Invalid time scale changed the scene");
	Expect(bool(runner.ConfigureFixedStep(0.02f)), "Fixed step setup failed");
	Expect(bool(runner.Tick(scene, 0.01f, nullptr, {})), "Initial frame failed");
	Expect(bool(scene.SetTimeScale(0)) && bool(runner.Tick(scene, 2, nullptr, {})), "Pause frame failed");
	const auto paused = runner.CurrentContext();
	Expect(std::abs(paused.unscaledSeconds - 2.01) < 1.e-6 && std::abs(paused.elapsedSeconds - 0.01) < 1.e-6 &&
	           paused.fixedElapsedSeconds == 0 && paused.frameIndex == 2,
	       "Pause or unscaled clock error");
	Ursa::Gui::Session gui;
	Expect(bool(runner.TickGui(scene, 1, nullptr, {}, gui, {}, {320, 240}, false)) &&
	           runner.CurrentContext().unscaledSeconds == paused.unscaledSeconds && runner.FrameIndex() == 2,
	       "Editor pause advanced a game clock");
	Expect(bool(scene.SetTimeScale(2)) && bool(runner.Tick(scene, 0.005f, nullptr, {})) &&
	           std::abs(runner.CurrentContext().fixedElapsedSeconds - 0.02) < 1.e-6,
	       "Paused time created a backlog or lost the partial step");
	Expect(bool(runner.Tick(scene, 0.2f, nullptr, {})) && std::abs(runner.ElapsedSeconds() - 0.27) < 1.e-6 &&
	           std::abs(runner.CurrentContext().unscaledSeconds - 2.215) < 1.e-6,
	       "Clamping changed the wall clock");
	Ursa::Scene next;
	Expect(bool(scene.ReplaceGraph(next)) && scene.TimeScale() == 1, "Replacement retained the old time scale");
	runner.Reset();
	Expect(runner.FrameIndex() == 0 && runner.CurrentContext().unscaledSeconds == 0 && runner.ElapsedSeconds() == 0,
	       "Runner reset retained time");
}

void TestSharedFrameOrderAndTime()
{
	Ursa::SceneFrameRunner runner;
	Expect(!runner.ConfigureFixedStep(0.0f, 2), "Zero fixed step was accepted");
	Expect(!runner.ConfigureFixedStep(0.02f, 0), "Zero step cap was accepted");
	Expect(static_cast<bool>(runner.ConfigureFixedStep(0.02f, 2)), "Valid fixed step configuration failed");

	Ursa::Scene scene;
	const auto node = scene.CreateGameObject();
	Expect(static_cast<bool>(node), "Could not create the test GameObject");
	Ursa::Vector<char> events;
	const auto traceId = scene.AddComponent<Trace>(node.value, events);
	Expect(static_cast<bool>(traceId), "Could not add the trace component");
	auto* trace = static_cast<Trace*>(scene.GetComponent(traceId.value));
	Ursa::FrameInput input;

	trace->expectedFrameDelta = 0.01f;
	Expect(static_cast<bool>(runner.Tick(scene, 0.01f, nullptr, input)), "First frame failed");
	Expect(events == Ursa::Vector<char>({'U', 'L'}), "A frame without a fixed step used the wrong phase order");

	events.clear();
	trace->expectedFrameDelta = 0.01f;
	Expect(static_cast<bool>(runner.Tick(scene, 0.01f, nullptr, input)), "Second frame failed");
	Expect(events == Ursa::Vector<char>({'F', 'U', 'L'}), "FixedUpdate did not run before Update");

	events.clear();
	trace->expectedFrameDelta = 0.04f;
	input.keys[static_cast<Ursa::Size>(Ursa::Key::W)] = true;
	Expect(static_cast<bool>(runner.Tick(scene, 0.04f, nullptr, input)), "Multi-step frame failed");
	Expect(events == Ursa::Vector<char>({'F', 'F', 'U', 'L'}), "Multiple fixed steps did not precede Update");
	Expect(trace->fixedTimes.size() == 3 && std::abs(trace->fixedTimes[0] - 0.02) < 1e-8 &&
	           std::abs(trace->fixedTimes[1] - 0.04) < 1e-8 && std::abs(trace->fixedTimes[2] - 0.06) < 1e-8,
	       "Fixed simulation time did not advance once per fixed step");
	Expect(trace->fixedPressEdges[1] && !trace->fixedPressEdges[2], "A press must reach only the first fixed step");

	events.clear();
	trace->expectedFrameDelta = 0.25f;
	Expect(static_cast<bool>(runner.Tick(scene, 1.0f, nullptr, input)), "Long frame failed");
	Expect(events == Ursa::Vector<char>({'F', 'F', 'U', 'L'}), "Long frame exceeded its fixed-step cap");
	Expect(trace->fixedTimes.size() == 5 && std::abs(trace->fixedTimes.back() - 0.1) < 1e-8,
	       "Dropped fixed-step backlog advanced simulation time");
	Expect(runner.FrameIndex() == 4 && std::abs(runner.ElapsedSeconds() - 0.31) < 1e-6,
	       "Frame index or clamped elapsed time changed");

	events.clear();
	trace->expectedFrameDelta = 0.02f;
	input.keys[static_cast<Ursa::Size>(Ursa::Key::W)] = false;
	Expect(static_cast<bool>(runner.Tick(scene, 0.02f, nullptr, input)), "Key release frame failed");
	Expect(events == Ursa::Vector<char>({'F', 'U', 'L'}) && trace->fixedReleaseEdges.back(),
	       "Input release edge was not available in the sampled frame");
	Expect(std::abs(trace->fixedTimes.back() - 0.12) < 1e-8 && std::abs(runner.ElapsedSeconds() - 0.33) < 1e-6,
	       "Fixed and frame clocks diverged after additional input sampling");
}
} // namespace

int RunFrameSchedulerTests()
{
	try
	{
		TestSharedFrameOrderAndTime();
		TestTimeScale();
		TestReplayClock();
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
