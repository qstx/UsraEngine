#pragma once

#include <Vfs/VirtualFileSystem.hpp>
#include <Vfs/VirtualPath.hpp>

namespace Ursa::Editor
{
class ProjectWorkspace;

class ProjectBrowserSettings final
{
public:
	void Reset();

	static String ProjectKeyForRoot(const String& projectRoot);
	bool Bind(VirtualFileSystem& files, const String& projectRoot, String& diagnostic);
	bool Synchronize(ProjectWorkspace& workspace, String& diagnostic);

	const String& ProjectKey() const
	{
		return settingsProject;
	}

	bool TwoColumnLayout() const
	{
		return twoColumnLayout;
	}

	const Vector<String>& FavoriteSearches() const
	{
		return favoriteSearches;
	}

	const Vector<String>& FavoriteAssetPaths() const
	{
		return favoriteAssetPaths;
	}

	bool IsFavoriteAsset(const String& path) const;
	bool IsFavoriteSearch(const String& search) const;
	void SetTwoColumnLayout(bool value, String& diagnostic);
	void AddFavoriteSearch(const String& search, String& diagnostic);
	void RemoveFavoriteSearchAt(Size index, String& diagnostic);
	void ToggleFavoriteAsset(const String& path, String& diagnostic);
	bool AddFavoriteAssets(const Vector<String>& paths, String& diagnostic);
	void RemoveFavoriteAssetAt(Size index, String& diagnostic);

private:
	void Persist(String& diagnostic);

	bool twoColumnLayout = true;
	Vector<String> favoriteSearches;
	Vector<String> favoriteAssetPaths;
	VirtualFileSystem* settingsFiles = nullptr;
	VirtualPath settingsPath;
	String settingsProject;
};
} // namespace Ursa::Editor
