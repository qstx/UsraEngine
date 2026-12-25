#include <Assets/ProjectBrowserOperations.hpp>

#include <Assets/ProjectBrowserSearch.hpp>
#include <Assets/AssetDatabase.hpp>
#include <Scene/EditorHierarchy.hpp>
#include <Workspace/ProjectWorkspace.hpp>
#include <algorithm>
#include <utility>

namespace Ursa::Editor
{
void ProjectBrowserClipboard::Reset()
{
	paths.clear();
	project.clear();
	cut = false;
}

void ProjectBrowserClipboard::BindProject(const String& projectKey)
{
	if (project != projectKey)
	{
		paths.clear();
		cut = false;
		project = projectKey;
	}
}

void ProjectBrowserClipboard::Clear()
{
	paths.clear();
	cut = false;
}

Result<void> ProjectBrowserClipboard::Set(const ProjectWorkspace& workspace,
                                          const Vector<EditorSelectionEntry>& entries, bool copyCut)
{
	Vector<VirtualPath> sources;
	if (entries.empty() || !workspace.Database())
	{
		return Result<void>::Failure("Project Copy and Cut require selected source assets");
	}
	::Ursa::Set<String> seen;
	for (const EditorSelectionEntry& entry : entries)
	{
		if (entry.kind != EditorSelectionKind::Asset || entry.assetRole != EditorAssetSelectionRole::Source ||
		    entry.assetLocalFileId || !entry.assetGuid || entry.IsMissing())
		{
			return Result<void>::Failure("Project Copy and Cut accept only source assets and folders");
		}
		auto source = workspace.Database()->SourcePath(entry.assetGuid);
		if (!source || source.value != entry.assetPath || source.value.scheme != workspace.Database()->SourceScheme())
		{
			return Result<void>::Failure("A selected source changed or disappeared before copying");
		}
		if (seen.insert(source.value.ToString()).second)
		{
			sources.push_back(source.value);
		}
	}
	for (Size index = 0; index < sources.size();)
	{
		bool nested = false;
		for (const VirtualPath& candidate : sources)
		{
			if (candidate == sources[index])
			{
				continue;
			}
			auto metadata = workspace.Database()->Metadata(candidate);
			if (metadata && metadata.value.folder && sources[index].relative.size() > candidate.relative.size() &&
			    sources[index].relative.compare(0, candidate.relative.size(), candidate.relative) == 0 &&
			    sources[index].relative[candidate.relative.size()] == '/')
			{
				nested = true;
				break;
			}
		}
		if (nested)
		{
			sources.erase(sources.begin() + index);
		}
		else
		{
			++index;
		}
	}
	paths = std::move(sources);
	cut = copyCut;
	return {};
}

Result<void> ProjectBrowserClipboard::Paste(ProjectWorkspace& workspace, ProjectBrowserModel& model,
                                            EditorSelectionContext& selection, EditorHierarchy& hierarchy,
                                            const ProjectBrowserActions& actions, const String& projectKey,
                                            const String& destinationFolder, bool readOnly)
{
	if (paths.empty() || project != projectKey)
	{
		return Result<void>::Failure("The Project clipboard is empty");
	}
	if (readOnly || !actions.pasteAssets)
	{
		return Result<void>::Failure("Project Paste is unavailable while the project is read-only");
	}
	auto pasted = actions.pasteAssets(paths, destinationFolder, cut);
	if (!pasted)
	{
		return Result<void>::Failure(pasted.error);
	}
	auto refreshed = model.Refresh(workspace);
	if (!refreshed)
	{
		return refreshed;
	}
	Vector<EditorSelectionEntry> pastedEntries;
	for (const VirtualPath& path : pasted.value)
	{
		if (const auto* asset = model.Find(path))
		{
			pastedEntries.push_back(ProjectBrowserAssetSelection(*asset));
		}
	}
	if (!pastedEntries.empty())
	{
		model.SelectAsset(pastedEntries.front().assetPath);
		selection.SelectEntries(std::move(pastedEntries), 0);
		hierarchy.ClearSelection();
	}
	model.ReconcileSelection(selection);
	if (cut)
	{
		paths.clear();
		cut = false;
	}
	return {};
}

bool CanProjectBrowserCopyOrCut(const EditorSelectionContext& selection)
{
	return !selection.entries.empty() && std::all_of(selection.entries.begin(), selection.entries.end(),
	                                                 [](const EditorSelectionEntry& entry)
	                                                 {
		                                                 return entry.kind == EditorSelectionKind::Asset &&
		                                                        entry.assetRole == EditorAssetSelectionRole::Source &&
		                                                        !entry.assetLocalFileId && entry.assetGuid &&
		                                                        !entry.IsMissing();
	                                                 });
}

Vector<VirtualPath> CollectProjectBrowserLabelTargets(const EditorSelectionContext& selection)
{
	Vector<VirtualPath> paths;
	for (const EditorSelectionEntry& selected : selection.entries)
	{
		if (selected.kind == EditorSelectionKind::Asset && !selected.IsMissing() &&
		    selected.assetRole == EditorAssetSelectionRole::Source && !selected.assetLocalFileId &&
		    std::find(paths.begin(), paths.end(), selected.assetPath) == paths.end())
		{
			paths.push_back(selected.assetPath);
		}
	}
	return paths;
}

Result<void> DuplicateProjectBrowserAssets(ProjectWorkspace& workspace, ProjectBrowserModel& model,
                                           EditorSelectionContext& selection, const ProjectBrowserActions& actions,
                                           bool readOnly, const Vector<EditorSelectionEntry>& entries)
{
	if (readOnly || !workspace.Database() || !actions.duplicateAssets || entries.empty())
	{
		return Result<void>::Failure("Duplicate requires writable Project source assets");
	}
	Vector<VirtualPath> sources;
	Set<String> seen;
	for (const EditorSelectionEntry& entry : entries)
	{
		if (entry.kind != EditorSelectionKind::Asset || entry.assetRole != EditorAssetSelectionRole::Source ||
		    entry.assetLocalFileId || !entry.assetGuid || entry.IsMissing())
		{
			return Result<void>::Failure("Duplicate accepts only project source assets and folders");
		}
		auto source = workspace.Database()->SourcePath(entry.assetGuid);
		if (!source || source.value != entry.assetPath || source.value.scheme != workspace.Database()->SourceScheme())
		{
			return Result<void>::Failure("A selected source changed or disappeared before duplication");
		}
		if (seen.insert(source.value.ToString()).second)
		{
			sources.push_back(source.value);
		}
	}
	auto duplicated = actions.duplicateAssets(sources);
	if (!duplicated)
	{
		return Result<void>::Failure(duplicated.error);
	}
	auto rebuilt = model.Refresh(workspace);
	if (!rebuilt)
	{
		return rebuilt;
	}
	Vector<EditorSelectionEntry> copies;
	for (const VirtualPath& path : duplicated.value)
	{
		if (const auto* asset = model.Find(path))
		{
			copies.push_back(ProjectBrowserAssetSelection(*asset));
		}
	}
	if (!copies.empty())
	{
		model.SelectAsset(copies.front().assetPath);
		selection.SelectEntries(std::move(copies), 0);
	}
	model.ReconcileSelection(selection);
	return Result<void>{};
}

Result<void> ExecuteProjectBrowserDelete(ProjectWorkspace& workspace, ProjectBrowserModel& model,
                                         EditorSelectionContext& selection, EditorHierarchy& hierarchy,
                                         const ProjectBrowserActions& actions,
                                         const Vector<EditorSelectionEntry>& entries, bool readOnly)
{
	auto plan = workspace.Database() ? PlanProjectSourceDelete(*workspace.Database(), entries, readOnly)
	                                 : Result<Vector<VirtualPath>>::Failure("Project AssetDatabase is unavailable");
	if (!plan)
	{
		return Result<void>::Failure(plan.error);
	}
	if (!actions.deleteAssets)
	{
		return Result<void>::Failure("Project Delete is unavailable");
	}
	auto deleted = actions.deleteAssets(plan.value);
	if (!deleted)
	{
		return deleted;
	}
	auto refreshed = model.Refresh(workspace);
	if (!refreshed)
	{
		return refreshed;
	}
	selection.Clear();
	hierarchy.ClearSelection();
	return {};
}

Result<void> AddProjectBrowserLabel(ProjectWorkspace& workspace, ProjectBrowserModel& model,
                                    const Vector<VirtualPath>& targets, const String& label)
{
	if (!workspace.Database())
	{
		return Result<void>::Failure("Project AssetDatabase is unavailable");
	}
	Result<void> added;
	for (const VirtualPath& path : targets)
	{
		added = workspace.Database()->AddLabel(path, label);
		if (!added)
		{
			return added;
		}
	}
	return model.Refresh(workspace);
}

bool BeginProjectBrowserRename(const ProjectBrowserModel& model, const EditorSelectionContext& selection, bool readOnly,
                               const ProjectBrowserActions& actions, String& sourcePath, String& initialName)
{
	const auto* primary = selection.PrimaryEntry();
	const ProjectBrowserEntry* asset =
	    primary && primary->kind == EditorSelectionKind::Asset && !primary->IsMissing() &&
	            primary->assetRole == EditorAssetSelectionRole::Source && !primary->assetLocalFileId
	        ? model.Find(primary->assetPath)
	        : nullptr;
	if (!asset || !actions.renameAsset || readOnly)
	{
		return false;
	}
	sourcePath = asset->path.relative;
	initialName = asset->name;
	if (!asset->folder)
	{
		const Size extension = initialName.rfind('.');
		if (extension != String::npos && extension > 0)
		{
			initialName.resize(extension);
		}
	}
	return true;
}

Result<void> CommitProjectBrowserRename(ProjectBrowserModel& model, EditorSelectionContext& selection,
                                        EditorHierarchy& hierarchy, const ProjectBrowserActions& actions,
                                        const String& sourcePath, const String& newName)
{
	const ProjectBrowserEntry* asset = model.Find(sourcePath);
	if (!asset || newName.empty() || newName.find_first_of("/\\") != String::npos || !actions.renameAsset)
	{
		return Result<void>::Failure("Enter a valid asset name");
	}
	String name = newName;
	if (!asset->folder && name.find('.') == String::npos)
	{
		const Size extension = asset->name.rfind('.');
		if (extension != String::npos && extension > 0)
		{
			name += asset->name.substr(extension);
		}
	}
	String relativePath = asset->path.relative;
	const Size separator = relativePath.rfind('/');
	relativePath = separator == String::npos ? name : relativePath.substr(0, separator + 1) + name;
	auto destination = VirtualPath::Parse(asset->path.scheme + ":" + relativePath);
	if (!destination)
	{
		return Result<void>::Failure(destination.error);
	}
	auto renamed = actions.renameAsset(asset->path, destination.value);
	if (!renamed)
	{
		return renamed;
	}
	model.SelectAsset(destination.value);
	selection.SelectAsset(destination.value);
	hierarchy.ClearSelection();
	return {};
}
} // namespace Ursa::Editor
