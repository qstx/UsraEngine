#pragma once

#include <Rendering/Scene/RenderSceneData.hpp>
#include <Scene/Scene.hpp>
#include <optional>
#include <functional>

namespace Ursa::Rendering
{
class RenderScene final : public RenderSceneData
{
public:
	using BuiltinShaderResolver = std::function<Result<std::shared_ptr<const Shader::ShaderAsset>>(ResourceId)>;
	Result<void> Capture(const Scene& scene, Float32 aspect, std::optional<CameraType> cameraFilter = {},
	                     std::optional<CameraData> cameraOverride = {},
	                     const BuiltinShaderResolver& resolveBuiltin = {});
	void ExcludeObjects(const Vector<ResourceId>& objectIds);

private:
	Result<void> Collect(const Scene& scene, const GameObject::Ptr& object, Float32 aspect,
	                     const BuiltinShaderResolver& resolveBuiltin);

	Size objectCount = 0;
	Vector<Mat4> scratchPalette;
	Vector<Mat4> scratchTransforms;
};
} // namespace Ursa::Rendering
