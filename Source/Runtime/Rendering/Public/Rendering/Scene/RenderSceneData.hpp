#pragma once
#include <Rendering/Scene/CameraData.hpp>
#include <Rendering/Scene/RenderObject.hpp>
#include <Rendering/Scene/SceneLighting.hpp>

namespace Ursa::Rendering
{
// Renderer-facing snapshot. Only the scene adapter populates the buffers.
class RenderSceneData
{
public:
	const Vector<RenderObject>& Objects() const
	{
		return objects;
	}

	const Vector<CameraData>& Cameras() const
	{
		return cameras;
	}

	const SceneLighting& Lighting() const
	{
		return lighting;
	}

	UInt64 Version() const
	{
		return version;
	}

	bool IsValid() const
	{
		return valid;
	}

protected:
	Vector<RenderObject> objects;
	Vector<CameraData> cameras;
	SceneLighting lighting;
	UInt64 version = 0;
	bool valid = false;
	~RenderSceneData() = default;
};
} // namespace Ursa::Rendering
