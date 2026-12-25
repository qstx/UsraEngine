#pragma once

#include <Gui/GuiSession.hpp>
#include <Vfs/VirtualFileSystem.hpp>
#include <Rendering/Resources/RenderFrameContext.hpp>

namespace Ursa::Gui
{
class Canvas final
{
public:
	static Result<std::shared_ptr<Canvas>> Create(Rhi::DevicePtr device, const VirtualFileSystem& files);
	~Canvas();
	Result<void> Build(const Session& session, Point viewport);
	Result<void> Record(Rendering::RenderFrameQueue& frames, const Rhi::CommandListPtr& command,
	                    const Rhi::TexturePtr& target);
	void Discard();
	bool HasDrawData() const;
	Float32 MeasureText(const String& text) const;

private:
	Canvas();
	struct State;
	std::unique_ptr<State> state;
};
} // namespace Ursa::Gui
