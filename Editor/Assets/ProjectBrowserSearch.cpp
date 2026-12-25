#include <Assets/ProjectBrowserSearch.hpp>

#include <algorithm>
#include <cctype>
#include <functional>

namespace Ursa::Editor
{
EditorSelectionEntry ProjectBrowserAssetSelection(const ProjectBrowserEntry& asset, UInt64 localFileId,
                                                  const String& resourceKind)
{
	EditorSelectionEntry entry;
	entry.kind = EditorSelectionKind::Asset;
	entry.assetPath = asset.path;
	entry.assetGuid = asset.guid;
	entry.assetLocalFileId = localFileId;
	entry.assetKind = resourceKind;
	entry.assetRole = localFileId ? EditorAssetSelectionRole::ImportedObject : EditorAssetSelectionRole::Source;
	return entry;
}

String FoldProjectBrowserSearchToken(String value)
{
	std::transform(value.begin(), value.end(), value.begin(),
	               [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
	return value;
}

bool ProjectBrowserSearchHasFilter(const String& query, const String& filter)
{
	Size begin = 0;
	while (begin < query.size())
	{
		while (begin < query.size() && std::isspace(static_cast<unsigned char>(query[begin])))
		{
			++begin;
		}
		Size end = begin;
		while (end < query.size() && !std::isspace(static_cast<unsigned char>(query[end])))
		{
			++end;
		}
		if (FoldProjectBrowserSearchToken(query.substr(begin, end - begin)) == FoldProjectBrowserSearchToken(filter))
		{
			return true;
		}
		begin = end;
	}
	return false;
}

String ToggleProjectBrowserSearchFilter(const String& query, const String& filter)
{
	Vector<String> terms;
	bool removeFilter = false;
	Size begin = 0;
	while (begin < query.size())
	{
		while (begin < query.size() && std::isspace(static_cast<unsigned char>(query[begin])))
		{
			++begin;
		}
		Size end = begin;
		while (end < query.size() && !std::isspace(static_cast<unsigned char>(query[end])))
		{
			++end;
		}
		String term = query.substr(begin, end - begin);
		if (!term.empty() && FoldProjectBrowserSearchToken(term) == FoldProjectBrowserSearchToken(filter))
		{
			removeFilter = true;
		}
		else if (!term.empty())
		{
			terms.push_back(std::move(term));
		}
		begin = end;
	}
	if (!removeFilter)
	{
		terms.push_back(filter);
	}
	String updated;
	for (const String& term : terms)
	{
		if (!updated.empty())
		{
			updated.push_back(' ');
		}
		updated += term;
	}
	return updated;
}

Vector<std::pair<String, String>> ProjectBrowserSearchTypeFilters(const AssetDatabase* database)
{
	Vector<std::pair<String, String>> types{
	    {"Folder", "folder"},     {"Scene", "scene"},          {"Prefab", "prefab"},
	    {"Material", "material"}, {"Shader", "shader"},        {"Mesh", "mesh"},
	    {"Texture", "texture"},   {"Texture 2D", "texture2d"}, {"Script", "script"}};
	if (database)
	{
		for (const ImportedArtifactRecord& object : database->VisibleImportedObjects())
		{
			if (!object.visibleInProject || object.kind.empty())
			{
				continue;
			}
			const String filter = FoldProjectBrowserSearchToken(object.kind);
			if (std::none_of(types.begin(), types.end(), [&](const auto& type) { return type.second == filter; }))
			{
				types.emplace_back(object.kind, filter);
			}
		}
	}
	std::sort(types.begin() + 9, types.end(),
	          [](const auto& left, const auto& right) { return left.first < right.first; });
	return types;
}

Vector<String> CollectProjectBrowserLabels(const ProjectBrowserModel& model)
{
	Vector<String> labels;
	std::function<void(const String&)> collectLabels = [&](const String& folder)
	{
		for (const ProjectBrowserEntry& asset : model.ChildAssets(folder))
		{
			for (const String& label : asset.labels)
			{
				if (std::find(labels.begin(), labels.end(), label) == labels.end())
				{
					labels.push_back(label);
				}
			}
		}
		for (const ProjectBrowserEntry& child : model.ChildFolders(folder))
		{
			collectLabels(child.path.relative);
		}
	};
	collectLabels({});
	std::sort(labels.begin(), labels.end());
	return labels;
}

Vector<EditorSelectionEntry> BuildProjectBrowserVisibleRows(const ProjectBrowserModel& model, const String& folder,
                                                            const String& search,
                                                            const Map<String, bool>& expandedAssets)
{
	Vector<EditorSelectionEntry> visibleRows;
	if (search.empty())
	{
		for (const auto& childFolder : model.ChildFolders(folder))
		{
			visibleRows.push_back(ProjectBrowserAssetSelection(childFolder));
		}
	}
	for (const auto& asset : model.ChildAssets(folder, search))
	{
		visibleRows.push_back(ProjectBrowserAssetSelection(asset));
		const auto expanded = expandedAssets.find(asset.guid.ToString());
		if ((expanded != expandedAssets.end() && expanded->second) || !search.empty())
		{
			for (const auto& object : asset.VisibleChildren(search))
			{
				if (!object.isMainObject && object.visibleInProject)
				{
					visibleRows.push_back(ProjectBrowserAssetSelection(asset, object.localFileId, object.kind));
				}
			}
		}
	}
	return visibleRows;
}
} // namespace Ursa::Editor
