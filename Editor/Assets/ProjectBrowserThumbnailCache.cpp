#include <Assets/ProjectBrowserThumbnailCache.hpp>

#include <Assets/ProjectBrowserModel.hpp>
#include <Assets/TextureImporter.hpp>
#include <Core/StringInterop.hpp>
#include <Workspace/ProjectWorkspace.hpp>

namespace Ursa::Editor
{
ProjectBrowserThumbnailCache::~ProjectBrowserThumbnailCache()
{
	Reset();
}

void ProjectBrowserThumbnailCache::Reset()
{
	Clear();
}

void ProjectBrowserThumbnailCache::Clear()
{
	if (thumbnailBridge)
	{
		for (const auto& [key, thumbnail] : textureThumbnails)
		{
			(void)key;
			if (thumbnail.id != ImTextureID_Invalid)
			{
				thumbnailBridge->RetireTexture(thumbnail.id);
			}
		}
	}
	textureThumbnails.clear();
	thumbnailBridge = nullptr;
	thumbnailProjectRoot.clear();
	thumbnailDatabaseRevision = 0;
}

ImTextureID ProjectBrowserThumbnailCache::Resolve(ProjectWorkspace& workspace, const ProjectBrowserEntry& asset,
                                                  UInt32& width, UInt32& height)
{
	width = 0;
	height = 0;
	if (asset.folder || asset.kind != ResourceKind::Texture || !workspace.Database())
	{
		return ImTextureID_Invalid;
	}
	ImGuiBridge* currentBridge = ImGuiBridge::Current();
	if (!currentBridge)
	{
		return ImTextureID_Invalid;
	}
	const String projectRoot = PathToUrsaString(workspace.ProjectRoot().lexically_normal());
	const UInt64 databaseRevision = workspace.Database()->Revision();
	if ((thumbnailBridge && thumbnailBridge != currentBridge) || thumbnailProjectRoot != projectRoot ||
	    thumbnailDatabaseRevision != databaseRevision)
	{
		Clear();
	}
	thumbnailBridge = currentBridge;
	thumbnailProjectRoot = projectRoot;
	thumbnailDatabaseRevision = databaseRevision;
	const String key = asset.guid.ToString();
	TextureThumbnail& thumbnail = textureThumbnails[key];
	if (!thumbnail.attempted)
	{
		thumbnail.attempted = true;
		TextureImportSettings settings;
		settings.generateMipmaps = false;
		settings.maxDimension = 256;
		auto decoded = TextureImporter::DecodeCandidate(workspace.Database()->Filesystem(), asset.path, settings);
		if (decoded)
		{
			auto uploaded = UploadTexturePreview(currentBridge->Device(), *currentBridge, decoded.value, thumbnail.id,
			                                     thumbnail.texture, thumbnail.sampler);
			if (uploaded)
			{
				thumbnail.width = decoded.value->GetWidth();
				thumbnail.height = decoded.value->GetHeight();
			}
			else
			{
				thumbnail.id = ImTextureID_Invalid;
			}
		}
	}
	width = thumbnail.width;
	height = thumbnail.height;
	return thumbnail.id;
}
} // namespace Ursa::Editor
