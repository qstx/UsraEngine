#pragma once
#include <Core/Types.hpp>

namespace Ursa::Rhi
{
enum class BindingType
{
	UniformBuffer,
	StorageBuffer,
	SampledTexture,
	StorageTexture,
	Sampler,
	CombinedImageSampler,
	DynamicUniformBuffer,
	DynamicStorageBuffer
};
enum class VertexFormat
{
	Float2,
	Float3,
	Float4,
	UInt4
};

struct LayoutBinding
{
	Ursa::UInt32 binding = 0;
	BindingType type = BindingType::UniformBuffer;
	Ursa::UInt32 count = 1;
	Ursa::UInt32 stages = 7;
};

} // namespace Ursa::Rhi
