#pragma once

#include <Assets/ProjectBrowserActions.hpp>
#include <Assets/ProjectBrowserModel.hpp>

namespace Ursa::Editor
{
class EditorHierarchy;
class ProjectWorkspace;

class ProjectBrowserClipboard final
{
public:
	void Reset();
	void BindProject(const String& projectKey);
	void Clear();

	bool Empty() const
	{
		return paths.empty();
	}

	bool Cut() const
	{
		return cut;
	}

	bool AvailableFor(const String& projectKey) const
	{
		return !paths.empty() && project == projectKey;
	}

	const Vector<VirtualPath>& Paths() const
	{
		return paths;
	}

	Result<void> Set(const ProjectWorkspace& workspace, const Vector<EditorSelectionEntry>& entries, bool cut);
	Result<void> Paste(ProjectWorkspace& workspace, ProjectBrowserModel& model, EditorSelectionContext& selection,
	                   EditorHierarchy& hierarchy, const ProjectBrowserActions& actions, const String& projectKey,
	                   const String& destinationFolder, bool readOnly);

private:
	Vector<VirtualPath> paths;
	String project;
	bool cut = false;
};

bool CanProjectBrowserCopyOrCut(const EditorSelectionContext& selection);
Vector<VirtualPath> CollectProjectBrowserLabelTargets(const EditorSelectionContext& selection);

Result<void> DuplicateProjectBrowserAssets(ProjectWorkspace& workspace, ProjectBrowserModel& model,
                                           EditorSelectionContext& selection, const ProjectBrowserActions& actions,
                                           bool readOnly, const Vector<EditorSelectionEntry>& entries);
Result<void> ExecuteProjectBrowserDelete(ProjectWorkspace& workspace, ProjectBrowserModel& model,
                                         EditorSelectionContext& selection, EditorHierarchy& hierarchy,
                                         const ProjectBrowserActions& actions,
                                         const Vector<EditorSelectionEntry>& entries, bool readOnly);
Result<void> AddProjectBrowserLabel(ProjectWorkspace& workspace, ProjectBrowserModel& model,
                                    const Vector<VirtualPath>& targets, const String& label);
bool BeginProjectBrowserRename(const ProjectBrowserModel& model, const EditorSelectionContext& selection, bool readOnly,
                               const ProjectBrowserActions& actions, String& sourcePath, String& initialName);
Result<void> CommitProjectBrowserRename(ProjectBrowserModel& model, EditorSelectionContext& selection,
                                        EditorHierarchy& hierarchy, const ProjectBrowserActions& actions,
                                        const String& sourcePath, const String& newName);
} // namespace Ursa::Editor
