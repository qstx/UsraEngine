#pragma once
#include <Core/Types.hpp>
#include <Core/Containers.hpp>
#include <Material/Color.hpp>
#include <Math/Vec3.hpp>
#include <Serialization/ResourceId.hpp>
#include <cstdint>

namespace Ursa
{
struct DirectionalLightData
{
	Vec3 direction{0.0f, 0.0f, -1.0f};
	Color color{};
	Ursa::Float32 intensity = 1.0f;
	bool castsShadows = true;
	Ursa::Float32 shadowStrength = 1.0f;
	Ursa::Float32 shadowBias = 0.001f;
	Ursa::Float32 shadowNormalBias = 0.01f;
	bool softShadows = false;
	ResourceId identity;
	Ursa::UInt32 layer = 0;
};

struct PointLightData
{
	Vec3 position{};
	Color color{};
	Ursa::Float32 intensity = 1.0f;
	Ursa::Float32 range = 10.0f;
	ResourceId identity;
	Ursa::UInt32 layer = 0;
};

struct SceneLighting
{
	static constexpr Ursa::UInt32 maxDirectionalLights = 4;
	static constexpr Ursa::UInt32 maxPointLights = 8;

	Color ambientColor{1.0f, 1.0f, 1.0f, 1.0f};
	Ursa::Float32 ambientIntensity = 0.1f;
	Vector<DirectionalLightData> directional;
	Vector<PointLightData> point;
};
} // namespace Ursa
