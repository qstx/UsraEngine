#pragma once

#include <Core/Result.hpp>
#include <Scene/Component.hpp>
#include <nlohmann/json.hpp>
#include <filesystem>

namespace Ursa
{
// Optional deterministic window-event replay for integration diagnostics.
// Dispatches through Window subscriptions; it never invokes a GUI control or
// SceneManager directly. Recordings are explicitly marked as injected input.
class FrameReplay final
{
public:
	// Opt in at test process startup, never during ordinary gameplay.
	static void UseNonInteractiveDiagnostics();
	static Result<std::unique_ptr<FrameReplay>> Open(const std::filesystem::path& path);
	Result<void> Feed(UInt32 frame, Window& window,
	                  const std::function<std::pair<Float64, Float64>(Float64, Float64)>& mapPointer = {});
	Result<void> Verify(UInt32 frame, const nlohmann::json& state);
	Result<void> Finish();

	// Window events do not update the OS polling state in a hidden Player.
	const FrameInput& Input() const
	{
		return physical;
	}

	Float32 FrameDelta() const
	{
		return 1.f / framesPerSecond;
	}

	// Steps are strictly ordered. Only serialize the scene at the next recorded step.
	bool NeedsState(UInt32 frame) const
	{
		return evidence.size() < steps.size() && steps[evidence.size()].at("frame").get<UInt32>() == frame;
	}

	// Populated by Feed for this simulation frame only.
	const std::filesystem::path& CapturePath() const
	{
		return capturePath;
	}

	bool HasCaptures() const
	{
		return hasCaptures;
	}

	UInt32 EndFrame() const
	{
		return steps.empty() ? 0 : steps.back().at("frame").get<UInt32>();
	}

private:
	nlohmann::json steps;
	nlohmann::json evidence = nlohmann::json::array();
	std::filesystem::path output;
	FrameInput physical;
	std::filesystem::path capturePath;
	bool hasCaptures = false;
	Float32 framesPerSecond = 60.f;
	UInt32 lastFrame = 0;
};
} // namespace Ursa
