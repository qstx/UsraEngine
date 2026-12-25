#include <Application/FrameReplay.hpp>
#include <Core/StringInterop.hpp>
#include <cmath>
#include <fstream>
#ifdef _MSC_VER
#include <crtdbg.h>
#include <cstdlib>
#endif

namespace Ursa
{
namespace
{
bool Matches(const nlohmann::json& actual, const nlohmann::json& expected)
{
	if (!expected.is_object())
	{
		return actual == expected;
	}
	if (!actual.is_object())
	{
		return false;
	}
	for (const auto& entry : expected.items())
	{
		if (!actual.contains(entry.key()) || !Matches(actual[entry.key()], entry.value()))
		{
			return false;
		}
	}
	return true;
}
} // namespace

void FrameReplay::UseNonInteractiveDiagnostics()
{
#ifdef _MSC_VER
	// An unattended replay must fail with a log instead of waiting on a CRT dialog.
	_set_error_mode(_OUT_TO_STDERR);
	_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
	_CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
	_set_abort_behavior(0, _CALL_REPORTFAULT);
#endif
}

Result<std::unique_ptr<FrameReplay>> FrameReplay::Open(const std::filesystem::path& path)
{
	try
	{
		std::ifstream input(path);
		nlohmann::json document;
		input >> document;
		if (document.value("format", "") != "UrsaFrameReplay" || document.value("version", 0) != 1 ||
		    !document.at("steps").is_array() || document.at("steps").empty())
		{
			return Result<std::unique_ptr<FrameReplay>>::Failure("Unsupported frame replay format");
		}
		auto result = std::make_unique<FrameReplay>();
		if (document.contains("framesPerSecond"))
		{
			const auto& value = document.at("framesPerSecond");
			if (!value.is_number())
			{
				return Result<std::unique_ptr<FrameReplay>>::Failure("Replay frame rate must be a number");
			}
			const auto rate = value.get<Float32>();
			if (!std::isfinite(rate) || rate <= 0 || !std::isfinite(1.f / rate))
			{
				return Result<std::unique_ptr<FrameReplay>>::Failure("Invalid replay frame rate");
			}
			result->framesPerSecond = rate;
		}
		result->steps = document.at("steps");
		result->output = path.parent_path() / std::filesystem::u8path(document.value("output", "ReplayResult.json"));
		UInt32 previous = 0;
		for (const auto& step : result->steps)
		{
			const auto& number = step.at("frame");
			if (!number.is_number_unsigned() || number.get<UInt64>() > UINT32_MAX)
			{
				return Result<std::unique_ptr<FrameReplay>>::Failure("Replay frame must be a positive UInt32");
			}
			const auto frame = number.get<UInt32>();
			if (step.contains("capture") && !step.at("capture").is_boolean())
			{
				return Result<std::unique_ptr<FrameReplay>>::Failure("Replay capture must be a boolean");
			}
			if (step.value("capture", false))
			{
				result->hasCaptures = true;
			}
			if (!frame || frame <= previous)
			{
				return Result<std::unique_ptr<FrameReplay>>::Failure("Replay frames must increase strictly");
			}
			previous = frame;
		}
		return Result<std::unique_ptr<FrameReplay>>::Success(std::move(result));
	}
	catch (const std::exception& error)
	{
		return Result<std::unique_ptr<FrameReplay>>::Failure(ToUrsaString(error.what()));
	}
}

Result<void> FrameReplay::Feed(UInt32 frame, Window& window,
                               const std::function<std::pair<Float64, Float64>(Float64, Float64)>& mapPointer)
{
	try
	{
		capturePath.clear();
		if (NeedsState(frame))
		{
			const auto& step = steps[evidence.size()];
			if (step.value("capture", false))
			{
				capturePath = output.parent_path() / ("Frame-" + std::to_string(frame) + ".png");
			}
			for (const auto& input : step.value("events", nlohmann::json::array()))
			{
				WindowEvent event;
				event.replaySeconds = static_cast<Float64>(frame - 1) / framesPerSecond;
				const auto type = input.at("type").get<std::string>();
				if (type == "Move")
				{
					event.type = WindowEventType::CursorMoved;
					event.x = input.at("x");
					event.y = input.at("y");
				}
				else if (type == "Focus")
				{
					event.type = WindowEventType::Focused;
					event.focused = input.at("focused").get<bool>();
					physical.focused = event.focused;
				}
				else if (type == "Down" || type == "Up")
				{
					event.type = type == "Down" ? WindowEventType::MousePressed : WindowEventType::MouseReleased;
					const int button = input.value("button", 0);
					if (button < 0 || button >= static_cast<int>(MouseButton::Other))
					{
						return Result<void>::Failure("Invalid replay button");
					}
					event.button = static_cast<MouseButton>(button);
					physical.mouseButtons[button] = type == "Down";
				}
				else if (type == "KeyDown" || type == "KeyUp")
				{
					event.type = type == "KeyDown" ? WindowEventType::KeyPressed : WindowEventType::KeyReleased;
					const auto key = input.at("key").get<UInt32>();
					if (key >= physical.keys.size() || key == static_cast<UInt32>(Key::Unknown))
					{
						return Result<void>::Failure("Invalid replay key");
					}
					event.key = static_cast<Key>(key);
					physical.keys[key] = type == "KeyDown";
				}
				else if (type == "Text")
				{
					event.type = WindowEventType::Character;
					event.codepoint = input.at("codepoint");
				}
				else
				{
					return Result<void>::Failure("Unknown replay event type: " + ToUrsaString(type));
				}
				if (event.type == WindowEventType::CursorMoved && mapPointer)
				{
					const auto mapped = mapPointer(event.x, event.y);
					event.x = mapped.first;
					event.y = mapped.second;
				}
				if (event.type == WindowEventType::CursorMoved)
				{
					physical.mouseX = static_cast<Float32>(event.x);
					physical.mouseY = static_cast<Float32>(event.y);
				}
				Detail::WindowAccess::Dispatch(window, event);
			}
		}
		return {};
	}
	catch (const std::exception& error)
	{
		return Result<void>::Failure(ToUrsaString(error.what()));
	}
}

Result<void> FrameReplay::Verify(UInt32 frame, const nlohmann::json& state)
{
	lastFrame = frame;
	if (NeedsState(frame))
	{
		const auto& step = steps[evidence.size()];
		const bool passed = !step.contains("expect") || Matches(state, step.at("expect"));
		evidence.push_back({{"frame", frame}, {"passed", passed}, {"state", state}});
		if (!passed)
		{
			std::ofstream file(output);
			file << nlohmann::json{{"injectedWindowInput", true},
			                       {"framesPerSecond", framesPerSecond},
			                       {"evidence", evidence}}
			            .dump(2);
			return Result<void>::Failure("Frame replay assertion failed at frame " +
			                             ToUrsaString(std::to_string(frame)) + ": " +
			                             ToUrsaString(step["expect"].dump()) + " actual=" + ToUrsaString(state.dump()));
		}
	}
	return {};
}

Result<void> FrameReplay::Finish()
{
	if (lastFrame < EndFrame() || evidence.size() != steps.size())
	{
		return Result<void>::Failure("Frame replay ended before all assertions executed");
	}
	std::ofstream file(output);
	file << nlohmann::json{{"injectedWindowInput", true}, {"framesPerSecond", framesPerSecond}, {"evidence", evidence}}
	            .dump(2);
	return file ? Result<void>{} : Result<void>::Failure("Could not write frame replay evidence");
}
} // namespace Ursa
