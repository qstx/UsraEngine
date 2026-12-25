#include <Assets/ProjectBrowserSettings.hpp>

#include <Core/StringInterop.hpp>
#include <Workspace/ProjectWorkspace.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <stdexcept>
#include <utility>
#include <vector>

namespace Ursa::Editor
{
void ProjectBrowserSettings::Reset()
{
	favoriteSearches.clear();
	favoriteAssetPaths.clear();
	settingsFiles = nullptr;
	settingsPath = {};
	settingsProject.clear();
}

String ProjectBrowserSettings::ProjectKeyForRoot(const String& projectRoot)
{
	UInt64 projectHash = 14695981039346656037ull;
	for (const unsigned char character : projectRoot)
	{
		projectHash ^= character;
		projectHash *= 1099511628211ull;
	}
	return ToUrsaString(std::to_string(projectHash));
}

bool ProjectBrowserSettings::Bind(VirtualFileSystem& files, const String& projectRoot, String& diagnostic)
{
	const String projectKey = ProjectKeyForRoot(projectRoot);
	if (settingsProject == projectKey)
	{
		return false;
	}
	settingsProject = projectKey;
	settingsFiles = &files;
	favoriteSearches.clear();
	favoriteAssetPaths.clear();
	twoColumnLayout = true;
	settingsPath = VirtualPath::Parse("user:Settings/ProjectBrowserFavorites/" + projectKey + ".json").value;
	if (!settingsFiles->IsMounted("user"))
	{
		return true;
	}
	auto exists = settingsFiles->Exists(settingsPath);
	if (!exists || !exists.value)
	{
		return true;
	}
	auto contents = settingsFiles->ReadText(settingsPath);
	try
	{
		if (!contents)
		{
			throw std::runtime_error(contents.error.c_str());
		}
		const auto document = nlohmann::json::parse(ToStdString(contents.value));
		if (document.contains("twoColumnLayout"))
		{
			twoColumnLayout = document.at("twoColumnLayout").get<bool>();
		}
		for (const auto& query : document.at("searches"))
		{
			const String value = ToUrsaString(query.get<std::string>());
			if (!value.empty() &&
			    std::find(favoriteSearches.begin(), favoriteSearches.end(), value) == favoriteSearches.end())
			{
				favoriteSearches.push_back(value);
			}
		}
		if (document.contains("assets"))
		{
			for (const auto& asset : document.at("assets"))
			{
				const String path = ToUrsaString(asset.get<std::string>());
				if (!path.empty() &&
				    std::find(favoriteAssetPaths.begin(), favoriteAssetPaths.end(), path) == favoriteAssetPaths.end())
				{
					favoriteAssetPaths.push_back(path);
				}
			}
		}
	}
	catch (const std::exception& error)
	{
		diagnostic = "Could not load Project favorites: " + ToUrsaString(error.what());
	}
	return true;
}

bool ProjectBrowserSettings::Synchronize(ProjectWorkspace& workspace, String& diagnostic)
{
	return Bind(workspace.Index().Filesystem(), PathToUrsaString(workspace.ProjectRoot().lexically_normal()),
	            diagnostic);
}

bool ProjectBrowserSettings::IsFavoriteAsset(const String& path) const
{
	return std::find(favoriteAssetPaths.begin(), favoriteAssetPaths.end(), path) != favoriteAssetPaths.end();
}

bool ProjectBrowserSettings::IsFavoriteSearch(const String& search) const
{
	return std::find(favoriteSearches.begin(), favoriteSearches.end(), search) != favoriteSearches.end();
}

void ProjectBrowserSettings::SetTwoColumnLayout(bool value, String& diagnostic)
{
	twoColumnLayout = value;
	Persist(diagnostic);
}

void ProjectBrowserSettings::AddFavoriteSearch(const String& search, String& diagnostic)
{
	if (search.empty() || IsFavoriteSearch(search))
	{
		return;
	}
	favoriteSearches.push_back(search);
	Persist(diagnostic);
}

void ProjectBrowserSettings::RemoveFavoriteSearchAt(Size index, String& diagnostic)
{
	if (index >= favoriteSearches.size())
	{
		return;
	}
	favoriteSearches.erase(favoriteSearches.begin() + index);
	Persist(diagnostic);
}

void ProjectBrowserSettings::ToggleFavoriteAsset(const String& path, String& diagnostic)
{
	const auto favorite = std::find(favoriteAssetPaths.begin(), favoriteAssetPaths.end(), path);
	if (favorite == favoriteAssetPaths.end())
	{
		favoriteAssetPaths.push_back(path);
	}
	else
	{
		favoriteAssetPaths.erase(favorite);
	}
	Persist(diagnostic);
}

bool ProjectBrowserSettings::AddFavoriteAssets(const Vector<String>& paths, String& diagnostic)
{
	bool changed = false;
	for (const String& path : paths)
	{
		if (std::find(favoriteAssetPaths.begin(), favoriteAssetPaths.end(), path) == favoriteAssetPaths.end())
		{
			favoriteAssetPaths.push_back(path);
			changed = true;
		}
	}
	if (changed)
	{
		Persist(diagnostic);
	}
	return changed;
}

void ProjectBrowserSettings::RemoveFavoriteAssetAt(Size index, String& diagnostic)
{
	if (index >= favoriteAssetPaths.size())
	{
		return;
	}
	favoriteAssetPaths.erase(favoriteAssetPaths.begin() + index);
	Persist(diagnostic);
}

void ProjectBrowserSettings::Persist(String& diagnostic)
{
	if (!settingsFiles || !settingsFiles->IsMounted("user"))
	{
		diagnostic = "Project browser settings require the user settings mount.";
		return;
	}
	std::vector<std::string> searches;
	std::vector<std::string> assets;
	searches.reserve(favoriteSearches.size());
	assets.reserve(favoriteAssetPaths.size());
	for (const String& favorite : favoriteSearches)
	{
		searches.push_back(ToStdString(favorite));
	}
	for (const String& favorite : favoriteAssetPaths)
	{
		assets.push_back(ToStdString(favorite));
	}
	const std::string serialized = nlohmann::json{
	    {"searches", std::move(searches)},
	    {"assets", std::move(assets)},
	    {"twoColumnLayout",
	     twoColumnLayout}}.dump(2);
	const auto* begin = reinterpret_cast<const UInt8*>(serialized.data());
	Vector<UInt8> bytes(begin, begin + serialized.size());
	auto saved = settingsFiles->WriteAtomic(settingsPath, bytes);
	diagnostic = saved ? String{} : "Could not save Project browser settings: " + saved.error;
}
} // namespace Ursa::Editor
