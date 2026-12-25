#pragma once

#include <Assets/AssetPreviewTexture.hpp>

namespace Ursa::Editor
{
class ProjectWorkspace;
struct ProjectBrowserEntry;

class ProjectBrowserThumbnailCache final
{
public:
	~ProjectBrowserThumbnailCache();

	void Reset();
	ImTextureID Resolve(ProjectWorkspace& workspace, const ProjectBrowserEntry& asset, UInt32& width, UInt32& height);

private:
	void Clear();

	struct TextureThumbnail
	{
		ImTextureID id = ImTextureID_Invalid;
		Rhi::TexturePtr texture;
		Rhi::SamplerPtr sampler;
		UInt32 width = 0;
		UInt32 height = 0;
		bool attempted = false;
	};

	Map<String, TextureThumbnail> textureThumbnails;
	ImGuiBridge* thumbnailBridge = nullptr;
	String thumbnailProjectRoot;
	UInt64 thumbnailDatabaseRevision = 0;
};
} // namespace Ursa::Editor
