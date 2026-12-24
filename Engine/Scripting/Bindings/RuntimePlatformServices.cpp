#include <Scripting/Bindings/RuntimeServices.hpp>
#include <Scripting/ManagedSceneApi.hpp>
#include <Application/SceneFrameRunner.hpp>

namespace Ursa::Scripting::Bindings
{
BindingHostAccess RuntimeServices::HostApi(BindingCall& call)
{
	void* token =
	    dynamic_cast<BindingHostServices*>(&call.context) ? call.context.Token() : SceneApi(call).bindingHostToken;
	if (!token)
	{
		throw std::runtime_error("Runtime host services have not been connected");
	}
	return BindingHostAccess(token);
}

Result<Wire::Value_Ursa_InputState> RuntimeServices::GetInput(BindingCall& call)
{
	const auto& api = SceneApi(call);
	api.RequireGameExecution();
	if (!api.frameContext)
	{
		return Result<Wire::Value_Ursa_InputState>::Failure("Input requires an active frame");
	}
	const auto& frame = *api.frameContext;
	const auto& input = frame.input;
	Wire::Value_Ursa_InputState state{};
	static_assert(FrameInput::keyCount <= 64);
	for (Size i = 0; i < input.keys.size(); ++i)
	{
		state.F_Keys |= UInt64(input.keys[i]) << i;
		state.F_Pressed |= UInt64(input.keyPressed[i]) << i;
		state.F_Released |= UInt64(input.keyReleased[i]) << i;
	}
	for (Size i = 0; i < 3; ++i)
	{
		state.F_Buttons |= UInt32(input.mouseButtons[i]) << i;
		state.F_ButtonsPressed |= UInt32(input.mousePressed[i]) << i;
		state.F_ButtonsReleased |= UInt32(input.mouseReleased[i]) << i;
	}
	state.F_Position = {input.mouseX, input.mouseY};
	state.F_Delta = {input.deltaX, input.deltaY};
	state.F_Scroll = {input.scrollX, input.scrollY};
	state.F_Focused = input.focused;
	state.F_Locked = frame.cursor && frame.cursor->Locked();
	return Result<Wire::Value_Ursa_InputState>::Success(state);
}

Result<void> RuntimeServices::SetCursorLocked(BindingCall& call, bool locked)
{
	const auto& api = SceneApi(call);
	api.RequireGameExecution();
	const auto* frame = api.frameContext;
	if (!frame || !frame->cursor || !frame->window)
	{
		return Result<void>::Failure("Cursor control requires an active game window");
	}
	if (!locked)
	{
		frame->cursor->Release();
	}
	else if (frame->input.focused && frame->input.pointerActive && frame->window->Focused())
	{
		frame->cursor->Lock(*frame->window);
	}
	return {};
}

Result<Wire::Value_Ursa_TimeState> RuntimeServices::GetTime(BindingCall& call)
{
	SceneApi(call).RequireGameExecution();
	const auto* frame = SceneApi(call).frameContext;
	if (!frame)
	{
		return Result<Wire::Value_Ursa_TimeState>::Failure("Time requires an active frame");
	}
	return Result<Wire::Value_Ursa_TimeState>::Success(
	    {frame->deltaSeconds, frame->fixedDeltaSeconds, frame->elapsedSeconds, frame->fixedElapsedSeconds,
	     frame->frameIndex, SceneApi(call).scene.TimeScale(), frame->unscaledDeltaSeconds, frame->unscaledSeconds});
}

Result<void> RuntimeServices::SetTimeScale(BindingCall& call, Float32 value)
{
	auto& api = SceneApi(call);
	api.RequireGameExecution();
	api.RequireSceneMutation();
	return api.scene.SetTimeScale(value);
}

Result<void> RuntimeServices::WriteLog(BindingCall& call, UInt32 level, const Utf8View& message)
{
	if (level > 5)
	{
		return Result<void>::Failure("Unknown Script log level");
	}
	auto host = HostApi(call);
	return host.Services().WriteScriptLog(level, ReadString(message));
}

Result<void> RuntimeServices::ReportHostMessage(BindingCall& call, UInt32 level, const Utf8View& message)
{
	auto host = HostApi(call);
	return host.Services().ReportHostMessage(level, ReadString(message));
}

Result<DataView> RuntimeServices::ReadFile(BindingCall& call, const Utf8View& path)
{
	if (auto* api = dynamic_cast<ManagedSceneApi*>(&call.context))
	{
		api->RequireGameExecution();
	}
	if (path.length == 0 || path.length > 4096)
	{
		return Result<DataView>::Failure("Invalid VFS path length");
	}
	auto host = HostApi(call);
	const auto bytes = TakeBindingResult(host.Services().ReadScriptFile(ReadString(path)));
	if (bytes.size() > 256ull * 1024 * 1024)
	{
		return Result<DataView>::Failure("VFS file exceeds the transfer budget");
	}
	return Result<DataView>::Success(call.arena.Array(bytes.data(), bytes.size()));
}

Result<void> RuntimeServices::WriteFile(BindingCall& call, const Utf8View& path, const DataView& bytes)
{
	if (auto* api = dynamic_cast<ManagedSceneApi*>(&call.context))
	{
		api->RequireGameExecution();
	}
	if (path.length == 0 || path.length > 4096 || bytes.length > 256ull * 1024 * 1024)
	{
		return Result<void>::Failure("VFS path or file exceeds the transfer budget");
	}
	auto host = HostApi(call);
	Vector<UInt8> content;
	if (bytes.length)
	{
		const auto* data = static_cast<const UInt8*>(bytes.data);
		content.assign(data, data + Size(bytes.length));
	}
	return host.Services().WriteScriptFile(ReadString(path), content);
}

Result<void> RuntimeServices::SetWindowTitle(BindingCall& call, const Utf8View& title)
{
	if (title.length > 1024)
	{
		return Result<void>::Failure("Window title exceeds 1024 UTF-8 bytes");
	}
	auto& api = SceneApi(call);
	api.RequireGameExecution();
	const auto text = ReadString(title);
	if (text.find('\0') != String::npos || !api.setWindowTitle)
	{
		return Result<void>::Failure("Window title requires a window callback and no embedded zero");
	}
	api.setWindowTitle(text);
	return {};
}
} // namespace Ursa::Scripting::Bindings
