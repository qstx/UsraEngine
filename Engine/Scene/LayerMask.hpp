#pragma once

#include <Core/Types.hpp>
#include <stdexcept>

namespace Ursa
{
struct LayerMask
{
	static constexpr UInt32 count = 32;
	static constexpr UInt32 allLayers = ~UInt32{0};
	static constexpr UInt32 ignoreRaycastLayer = UInt32{1} << 2;
	static constexpr UInt32 defaultRaycastLayers = allLayers & ~ignoreRaycastLayer;

	UInt32 value = 0;

	static constexpr LayerMask FromLayer(UInt32 layer)
	{
		if (layer >= count)
		{
			throw std::out_of_range("Layer must be between 0 and 31");
		}
		return {UInt32{1} << layer};
	}

	constexpr bool Contains(UInt32 layer) const
	{
		return layer < count && (value & (UInt32{1} << layer)) != 0;
	}
};
} // namespace Ursa
