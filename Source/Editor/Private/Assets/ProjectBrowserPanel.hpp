#pragma once

#include <Assets/ProjectBrowserActions.hpp>
#include <Assets/ProjectBrowserModel.hpp>
#include <Assets/ProjectBrowserOperations.hpp>
#include <Assets/ProjectBrowserSettings.hpp>
#include <Assets/ProjectBrowserThumbnailCache.hpp>
#include <Scene/EditorHierarchy.hpp>
#include <Workspace/EditorCommands.hpp>
#include <Workspace/EditorDragSession.hpp>
#include <Workspace/EditorSelectionContext.hpp>
#include <Ui/ImGuiBridge.hpp>
#include <functional>

namespace Ursa::Editor
{
class ProjectBrowserPanel final
{
public:
	~ProjectBrowserPanel();

	void Reset();

	void RequestRenameSelected();
	void RequestDeleteSelected(const EditorSelectionContext& selection);

	Result<void> Draw(ProjectWorkspace& workspace, ProjectBrowserModel& model, EditorSelectionContext& selection,
	                  EditorHierarchy& hierarchy, bool& open, bool readOnly, String& diagnostic,
	                  const ProjectBrowserActions& actions, const EditorHierarchy::InputAction& inputAction = {});

private:
	enum class ColumnFocusRequest
	{
		None,
		FolderTree,
		Contents
	};

	void CaptureMenuContext(const String& key, const EditorSelectionContext& selection);
	Result<void> ExecuteMenuCommand(const String& key, const String& commandId, const String& label,
	                                const EditorSelectionContext& selection,
	                                const EditorCommandAvailability& availability,
	                                const EditorCommandAction& action) const;
	Result<void> CanExecuteMenuCommand(const String& key, const String& commandId, const String& label,
	                                   const EditorSelectionContext& selection,
	                                   const EditorCommandAvailability& availability) const;

	Map<String, bool> expandedAssets;
	bool contentRowKeyboardFocused = false;
	ColumnFocusRequest columnFocusRequest = ColumnFocusRequest::None;
	bool gridView = false;
	Int32 gridIconSize = 64;
	Ursa::Array<char, 256> searchText{};
	Ursa::Array<char, 256> destinationPath{};
	Ursa::Array<char, 128> folderName{};
	Ursa::Array<char, 128> labelName{};
	bool createFolderRequested = false;
	bool addLabelRequested = false;
	Vector<VirtualPath> labelTargets;
	String labelDiagnostic;
	bool renameRequested = false;
	bool renameEditing = false;
	bool renameFocusRequested = false;
	String renameSourcePath;
	Ursa::Array<char, 256> renameName{};
	bool deleteRequested = false;
	Vector<EditorSelectionEntry> deleteTargets;
	String deleteDiagnostic;
	String backgroundMenuFolder;
	Map<String, EditorCommandContext> contextMenuTargets;

	ProjectBrowserSettings settings;
	ProjectBrowserClipboard clipboard;
	ProjectBrowserThumbnailCache thumbnails;
};
} // namespace Ursa::Editor
