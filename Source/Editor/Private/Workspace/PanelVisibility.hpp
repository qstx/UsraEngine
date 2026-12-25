#pragma once

#include <Core/Result.hpp>

namespace Ursa::Editor
{
class ProjectWorkspace;

struct PanelVisibility
{
	bool showProjectPanel = true;
	bool showHierarchyPanel = true;
	bool showInspectorPanel = true;
	bool showScenePanel = true;
	bool showGamePanel = true;
	bool showConsolePanel = true;

	Result<void> Load(ProjectWorkspace* workspace);
	Result<void> Save(ProjectWorkspace* workspace);

private:
	String savedPanelVisibility;
};
} // namespace Ursa::Editor
