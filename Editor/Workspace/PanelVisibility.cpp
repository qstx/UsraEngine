#include <Workspace/PanelVisibility.hpp>
#include <Workspace/ProjectWorkspace.hpp>
#include <Core/StringInterop.hpp>
#include <nlohmann/json.hpp>

namespace Ursa::Editor
{
Result<void> PanelVisibility::Load(ProjectWorkspace* workspace)
{
	if (!workspace)
	{
		return {};
	}
	const auto path = VirtualPath::Parse(String(editorLibraryScheme) + ":Editor/Workspace/PanelVisibility.json");
	if (!path)
	{
		return Result<void>::Failure(path.error);
	}
	auto exists = workspace->Index().Filesystem().Exists(path.value);
	if (!exists)
	{
		return Result<void>::Failure(exists.error);
	}
	if (!exists.value)
	{
		savedPanelVisibility.clear();
		return {};
	}
	auto text = workspace->Index().Filesystem().ReadText(path.value);
	if (!text)
	{
		return Result<void>::Failure(text.error);
	}
	try
	{
		const nlohmann::json state = nlohmann::json::parse(ToStdString(text.value));
		if (!state.is_object())
		{
			return Result<void>::Failure("Editor panel state must be a JSON object");
		}
		auto readFlag = [&](const char* name, bool& value)
		{
			if (state.contains(name) && state[name].is_boolean())
			{
				value = state[name].get<bool>();
			}
		};
		readFlag("project", showProjectPanel);
		readFlag("hierarchy", showHierarchyPanel);
		readFlag("inspector", showInspectorPanel);
		readFlag("scene", showScenePanel);
		readFlag("game", showGamePanel);
		readFlag("console", showConsolePanel);
		savedPanelVisibility = ToUrsaString(state.dump());
		return {};
	}
	catch (const nlohmann::json::exception& error)
	{
		return Result<void>::Failure("Cannot parse Editor panel state: " + ToUrsaString(error.what()));
	}
}

Result<void> PanelVisibility::Save(ProjectWorkspace* workspace)
{
	if (!workspace)
	{
		return {};
	}
	const nlohmann::json state = {{"project", showProjectPanel},     {"hierarchy", showHierarchyPanel},
	                              {"inspector", showInspectorPanel}, {"scene", showScenePanel},
	                              {"game", showGamePanel},           {"console", showConsolePanel}};
	const String encoded = ToUrsaString(state.dump());
	if (encoded == savedPanelVisibility)
	{
		return {};
	}
	const auto path = VirtualPath::Parse(String(editorLibraryScheme) + ":Editor/Workspace/PanelVisibility.json");
	if (!path)
	{
		return Result<void>::Failure(path.error);
	}
	const std::string native = ToStdString(encoded);
	Vector<UInt8> bytes;
	bytes.reserve(native.size());
	for (unsigned char character : native)
	{
		bytes.push_back(character);
	}
	auto written = workspace->Index().Filesystem().WriteAtomic(path.value, bytes);
	if (written)
	{
		savedPanelVisibility = encoded;
	}
	return written;
}
} // namespace Ursa::Editor
