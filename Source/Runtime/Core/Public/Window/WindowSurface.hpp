#pragma once
#include <Core/Types.hpp>

namespace Ursa
{
class WindowSurface
{
public:
	virtual ~WindowSurface() = default;
	virtual void* NativeSurfaceHandle() const = 0;
	virtual UInt32 FramebufferWidth() const = 0;
	virtual UInt32 FramebufferHeight() const = 0;
};
} // namespace Ursa
