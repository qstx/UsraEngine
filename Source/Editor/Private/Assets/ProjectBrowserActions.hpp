#pragma once

#include <Assets/ProjectBrowserModel.hpp>
#include <functional>

namespace Ursa::Editor
{
struct ProjectBrowserFileDrop
{
	Float64 x = 0.0;
	Float64 y = 0.0;
	Vector<String> paths;
};

struct ProjectBrowserActions
{
	std::function<Result<void>()> refresh;
	std::function<Result<void>(const String&)> createFolder;
	std::function<Result<void>(ResourceKind, MaterialType, const String&)> createAsset;
	const Vector<ScriptTypeDescriptor>* scriptableAssetTypes = nullptr;
	std::function<Result<void>(const ScriptTypeDescriptor&, const String&)> createScriptableAsset;
	std::function<Result<void>(const VirtualPath&, const VirtualPath&)> renameAsset;
	std::function<Result<void>(const Vector<AssetMoveRequest>&)> moveAssets;
	std::function<Result<void>(const Vector<VirtualPath>&)> deleteAssets;
	std::function<Result<void>(const Vector<VirtualPath>&)> reimportAssets;
	std::function<Result<Vector<VirtualPath>>(const Vector<VirtualPath>&)> duplicateAssets;
	std::function<Result<Vector<VirtualPath>>(const Vector<VirtualPath>&, const String&, bool)> pasteAssets;
	std::function<Result<void>(const ProjectBrowserEntry&)> openAsset;
	std::function<Result<void>(const EditorDragSession&, const String&)> exportScenePrefabs;
	std::function<Vector<ProjectBrowserFileDrop>()> takeExternalFileDrops;
	std::function<Result<void>(const Vector<String>&, const String&)> importExternalFiles;
};
} // namespace Ursa::Editor
