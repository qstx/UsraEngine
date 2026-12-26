#include <Ui/EditorIcons.hpp>
#include <Serialization/PrefabResource.hpp>
#include <Core/Types.hpp>
#include <Core/StringInterop.hpp>
#include <Scene/EditorHierarchy.hpp>
#include <Workspace/EditorDragSession.hpp>
#include <Inspector/ReferencePicker.hpp>
#include <Serialization/PrefabAsset.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>

namespace Ursa::Editor
{
namespace
{
EditorSelectionEntry GameObjectSelection(ResourceId documentId, ResourceId objectId, bool playSession = false)
{
	EditorSelectionEntry entry;
	entry.kind = EditorSelectionKind::GameObject;
	entry.documentId = documentId;
	entry.objectId = objectId;
	entry.playSession = playSession;
	return entry;
}

bool IsHierarchyRenameShortcutPressed()
{
	const ImGuiIO& io = ImGui::GetIO();
	if (io.KeyShift || io.KeyCtrl || io.KeyAlt || io.KeySuper)
	{
		return false;
	}
#if defined(__APPLE__)
	return ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
#else
	return ImGui::IsKeyPressed(ImGuiKey_F2, false);
#endif
}

const char* HierarchyRenameShortcutLabel()
{
#if defined(__APPLE__)
	return "Enter";
#else
	return "F2";
#endif
}

Vector<EditorSelectionEntry> OutermostPrefabRoots(const Scene& scene, const Vector<EditorSelectionEntry>& selection,
                                                  const Map<String, bool>& prefabObjects, ResourceId documentId)
{
	Vector<EditorSelectionEntry> roots;
	for (const EditorSelectionEntry& entry : selection)
	{
		if (entry.kind != EditorSelectionKind::GameObject || entry.documentId != documentId || entry.playSession ||
		    entry.IsMissing() || prefabObjects.find(entry.objectId.ToString()) == prefabObjects.end())
		{
			continue;
		}
		auto object = scene.GameObjectById(entry.objectId);
		if (!object)
		{
			continue;
		}
		GameObject::Ptr root = object.value;
		while (auto parent = root->Parent())
		{
			auto parentId = scene.PersistentId(parent);
			if (!parentId || prefabObjects.find(parentId.value.ToString()) == prefabObjects.end())
			{
				break;
			}
			root = std::move(parent);
		}
		const auto rootId = scene.PersistentId(root);
		if (rootId)
		{
			EditorSelectionEntry rootEntry = GameObjectSelection(documentId, rootId.value);
			if (std::none_of(roots.begin(), roots.end(),
			                 [&](const auto& existing) { return existing.SameIdentity(rootEntry); }))
			{
				roots.push_back(std::move(rootEntry));
			}
		}
	}
	return roots;
}

Vector<GameObject::Ptr> OrderedGameObjects(const Vector<GameObject::Ptr>& objects, bool alphabetical)
{
	if (!alphabetical)
	{
		return objects;
	}

	struct NamedObject
	{
		String sortName;
		GameObject::Ptr object;
	};

	Vector<NamedObject> named;
	named.reserve(objects.size());
	for (const GameObject::Ptr& object : objects)
	{
		const auto name = object ? object->Name() : Result<String>::Failure("Missing GameObject");
		named.push_back({name ? name.value : String{}, object});
	}
	std::stable_sort(named.begin(), named.end(),
	                 [](const NamedObject& left, const NamedObject& right)
	                 {
		                 Size leftIndex = 0;
		                 Size rightIndex = 0;
		                 while (leftIndex < left.sortName.size() && rightIndex < right.sortName.size())
		                 {
			                 const unsigned char leftCharacter = static_cast<unsigned char>(left.sortName[leftIndex]);
			                 const unsigned char rightCharacter =
			                     static_cast<unsigned char>(right.sortName[rightIndex]);
			                 if (std::isdigit(leftCharacter) && std::isdigit(rightCharacter))
			                 {
				                 Size leftDigits = leftIndex;
				                 Size rightDigits = rightIndex;
				                 while (leftDigits < left.sortName.size() && left.sortName[leftDigits] == '0')
				                 {
					                 ++leftDigits;
				                 }
				                 while (rightDigits < right.sortName.size() && right.sortName[rightDigits] == '0')
				                 {
					                 ++rightDigits;
				                 }
				                 Size leftEnd = leftDigits;
				                 Size rightEnd = rightDigits;
				                 while (leftEnd < left.sortName.size() &&
				                        std::isdigit(static_cast<unsigned char>(left.sortName[leftEnd])))
				                 {
					                 ++leftEnd;
				                 }
				                 while (rightEnd < right.sortName.size() &&
				                        std::isdigit(static_cast<unsigned char>(right.sortName[rightEnd])))
				                 {
					                 ++rightEnd;
				                 }
				                 const Size leftLength = leftEnd - leftDigits;
				                 const Size rightLength = rightEnd - rightDigits;
				                 if (leftLength != rightLength)
				                 {
					                 return leftLength < rightLength;
				                 }
				                 const int comparison = left.sortName.compare(leftDigits, leftLength, right.sortName,
				                                                              rightDigits, rightLength);
				                 if (comparison != 0)
				                 {
					                 return comparison < 0;
				                 }
				                 Size leftFullEnd = leftEnd;
				                 Size rightFullEnd = rightEnd;
				                 while (leftFullEnd < left.sortName.size() &&
				                        std::isdigit(static_cast<unsigned char>(left.sortName[leftFullEnd])))
				                 {
					                 ++leftFullEnd;
				                 }
				                 while (rightFullEnd < right.sortName.size() &&
				                        std::isdigit(static_cast<unsigned char>(right.sortName[rightFullEnd])))
				                 {
					                 ++rightFullEnd;
				                 }
				                 if (leftFullEnd - leftIndex != rightFullEnd - rightIndex)
				                 {
					                 return leftFullEnd - leftIndex < rightFullEnd - rightIndex;
				                 }
				                 leftIndex = leftFullEnd;
				                 rightIndex = rightFullEnd;
				                 continue;
			                 }
			                 const int leftLower = std::tolower(leftCharacter);
			                 const int rightLower = std::tolower(rightCharacter);
			                 if (leftLower != rightLower)
			                 {
				                 return leftLower < rightLower;
			                 }
			                 ++leftIndex;
			                 ++rightIndex;
		                 }
		                 return left.sortName.size() < right.sortName.size();
	                 });
	Vector<GameObject::Ptr> result;
	result.reserve(named.size());
	for (NamedObject& item : named)
	{
		result.push_back(std::move(item.object));
	}
	return result;
}

void AppendVisibleRows(const Scene& scene, GameObject::Ptr object, ResourceId documentId,
                       Vector<EditorSelectionEntry>& visibleRows, const char* treeNodeId, bool playSession,
                       const Map<String, bool>& searchMatches, bool filtering, bool expandFilteredBranches,
                       bool alphabetical)
{
	const auto id = scene.PersistentId(object);
	const auto children = scene.ChildrenOf(object);
	if (!id || !children)
	{
		return;
	}
	if (filtering)
	{
		const auto match = searchMatches.find(id.value.ToString());
		if (match == searchMatches.end() || !match->second)
		{
			return;
		}
	}
	visibleRows.push_back(GameObjectSelection(documentId, id.value, playSession));
	if (children.value.empty())
	{
		return;
	}
	const String key = id.value.ToString();
	ImGui::PushID(key.c_str());
	const bool open = (filtering && expandFilteredBranches) || ImGui::TreeNodeGetOpen(ImGui::GetID(treeNodeId));
	ImGui::PopID();
	if (open)
	{
		for (const auto& child : OrderedGameObjects(children.value, alphabetical))
		{
			AppendVisibleRows(scene, child, documentId, visibleRows, treeNodeId, playSession, searchMatches, filtering,
			                  expandFilteredBranches, alphabetical);
		}
	}
}

void AppendVisibleRows(const GameObject::Ptr& object, ResourceId documentId, Vector<EditorSelectionEntry>& visibleRows,
                       const char* treeNodeId, const Map<String, bool>& searchMatches, bool filtering,
                       bool expandFilteredBranches)
{
	if (!object)
	{
		return;
	}
	if (filtering)
	{
		const auto match = searchMatches.find(object->Id().ToString());
		if (match == searchMatches.end() || !match->second)
		{
			return;
		}
	}
	visibleRows.push_back(GameObjectSelection(documentId, object->Id()));
	const auto children = object->Children();
	if (children.empty())
	{
		return;
	}
	const String key = object->Id().ToString();
	ImGui::PushID(key.c_str());
	const bool open = (filtering && expandFilteredBranches) || ImGui::TreeNodeGetOpen(ImGui::GetID(treeNodeId));
	ImGui::PopID();
	if (open)
	{
		for (const auto& child : children)
		{
			AppendVisibleRows(child, documentId, visibleRows, treeNodeId, searchMatches, filtering,
			                  expandFilteredBranches);
		}
	}
}

bool MatchesHierarchySearch(const GameObject::Ptr& object, const ImGuiTextFilter& filter, bool typeOnly)
{
	if (!object)
	{
		return false;
	}
	const auto name = object->Name();
	const bool nameMatches = !typeOnly && name && filter.PassFilter(name.value.c_str());
	const auto components = object->Components();
	const bool typeMatches =
	    std::any_of(components.begin(), components.end(), [&](const Component* component)
	                { return component && filter.PassFilter(component->SerializationType().c_str()); });
	return nameMatches || typeMatches;
}

bool BuildSceneSearchMatches(const Scene& scene, const GameObject::Ptr& object, const ImGuiTextFilter& filter,
                             bool typeOnly, Map<String, bool>& matches, Map<String, bool>& directMatches)
{
	const auto id = scene.PersistentId(object);
	const auto children = scene.ChildrenOf(object);
	if (!id || !children)
	{
		return false;
	}
	const bool directMatch = MatchesHierarchySearch(object, filter, typeOnly);
	bool matched = directMatch;
	for (const auto& child : children.value)
	{
		matched = BuildSceneSearchMatches(scene, child, filter, typeOnly, matches, directMatches) || matched;
	}
	matches.emplace(id.value.ToString(), matched);
	directMatches.emplace(id.value.ToString(), directMatch);
	return matched;
}

bool BuildPrefabSearchMatches(const GameObject::Ptr& object, const ImGuiTextFilter& filter, bool typeOnly,
                              Map<String, bool>& matches, Map<String, bool>& directMatches)
{
	if (!object)
	{
		return false;
	}
	const bool directMatch = MatchesHierarchySearch(object, filter, typeOnly);
	bool matched = directMatch;
	for (const auto& child : object->Children())
	{
		matched = BuildPrefabSearchMatches(child, filter, typeOnly, matches, directMatches) || matched;
	}
	matches.emplace(object->Id().ToString(), matched);
	directMatches.emplace(object->Id().ToString(), directMatch);
	return matched;
}

void SetLegacySelected(EditorSelectionContext* selection, ResourceId& selected)
{
	if (!selection)
	{
		return;
	}
	const auto* primary = selection->PrimaryEntry();
	selected = primary && primary->kind == EditorSelectionKind::GameObject ? primary->objectId : ResourceId{};
}

Result<EditorDragPayload> BeginHierarchyDragSession(const EditorSelectionContext& selection,
                                                    const EditorSelectionEntry& clicked,
                                                    const Vector<EditorSelectionEntry>& visibleRows)
{
	const bool clickedSelected = selection.Contains(clicked);
	const bool addToExistingSelection = ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper;
	if (!clickedSelected && !addToExistingSelection)
	{
		return BeginEditorDragSession({clicked}, selection.revision);
	}
	Vector<EditorSelectionEntry> sources;
	sources.reserve(selection.entries.size() + (clickedSelected ? 0 : 1));
	for (const auto& row : visibleRows)
	{
		if (selection.Contains(row) || row.SameIdentity(clicked))
		{
			sources.push_back(row);
		}
	}
	for (const auto& entry : selection.entries)
	{
		if (std::none_of(sources.begin(), sources.end(),
		                 [&](const auto& source) { return source.SameIdentity(entry); }))
		{
			sources.push_back(entry);
		}
	}
	if (std::none_of(sources.begin(), sources.end(), [&](const auto& source) { return source.SameIdentity(clicked); }))
	{
		sources.push_back(clicked);
	}
	return BeginEditorDragSession(sources, selection.revision);
}

bool SelectHierarchyEntry(const EditorSelectionEntry& entry, const Vector<EditorSelectionEntry>& visibleRows,
                          EditorSelectionContext* selection, ResourceId& selected, bool extend,
                          ResourceId& keyboardFocusTarget)
{
	const bool accepted = selection ? selection->SelectClicked(entry, visibleRows, false, extend) : true;
	if (!accepted)
	{
		return false;
	}
	if (selection)
	{
		SetLegacySelected(selection, selected);
	}
	else
	{
		selected = entry.objectId;
	}
	keyboardFocusTarget = entry.objectId;
	return true;
}

bool NavigateHierarchySelectionByOffset(const Vector<EditorSelectionEntry>& visibleRows,
                                        EditorSelectionContext* selection, ResourceId& selected, Int32 offset,
                                        bool extend, ResourceId& keyboardFocusTarget)
{
	if (visibleRows.empty() || offset == 0)
	{
		return false;
	}
	const EditorSelectionEntry* primary = selection ? selection->PrimaryEntry() : nullptr;
	const ResourceId currentId =
	    primary && primary->kind == EditorSelectionKind::GameObject ? primary->objectId : selected;
	const auto current = std::find_if(visibleRows.begin(), visibleRows.end(),
	                                  [&](const EditorSelectionEntry& entry) { return entry.objectId == currentId; });
	const Int64 currentIndex =
	    current == visibleRows.end() ? -1 : static_cast<Int64>(std::distance(visibleRows.begin(), current));
	const Int64 lastIndex = static_cast<Int64>(visibleRows.size() - 1);
	const Int64 target = std::clamp<Int64>(currentIndex + offset, 0, lastIndex);
	if (target == currentIndex)
	{
		return false;
	}
	const Size targetIndex = static_cast<Size>(target);
	return SelectHierarchyEntry(visibleRows[targetIndex], visibleRows, selection, selected, extend,
	                            keyboardFocusTarget);
}

bool NavigateHierarchySelection(const Vector<EditorSelectionEntry>& visibleRows, EditorSelectionContext* selection,
                                ResourceId& selected, Int32 direction, bool extend, ResourceId& keyboardFocusTarget)
{
	return NavigateHierarchySelectionByOffset(visibleRows, selection, selected, direction, extend, keyboardFocusTarget);
}

bool NavigateHierarchySelectionToEdge(const Vector<EditorSelectionEntry>& visibleRows,
                                      EditorSelectionContext* selection, ResourceId& selected, bool last, bool extend,
                                      ResourceId& keyboardFocusTarget)
{
	if (visibleRows.empty())
	{
		return false;
	}
	const Size targetIndex = last ? visibleRows.size() - 1 : 0;
	return SelectHierarchyEntry(visibleRows[targetIndex], visibleRows, selection, selected, extend,
	                            keyboardFocusTarget);
}

bool EnsureHierarchySelectionVisible(const Vector<EditorSelectionEntry>& visibleRows, EditorSelectionContext* selection,
                                     ResourceId documentId, ResourceId& selected, ResourceId& keyboardFocusTarget)
{
	if (visibleRows.empty())
	{
		return false;
	}
	const auto* primary = selection ? selection->PrimaryEntry() : nullptr;
	const ResourceId activeId =
	    primary && primary->kind == EditorSelectionKind::GameObject && primary->documentId == documentId
	        ? primary->objectId
	        : selected;
	const auto active = std::find_if(visibleRows.begin(), visibleRows.end(), [&](const EditorSelectionEntry& entry)
	                                 { return entry.objectId == activeId && entry.documentId == documentId; });
	if (active != visibleRows.end())
	{
		keyboardFocusTarget = active->objectId;
		return true;
	}
	return SelectHierarchyEntry(visibleRows.front(), visibleRows, selection, selected, false, keyboardFocusTarget);
}

bool IsHierarchyNodeOpen(const String& key, const char* nodeId)
{
	ImGui::PushID(key.c_str());
	const bool open = ImGui::TreeNodeGetOpen(ImGui::GetID(nodeId));
	ImGui::PopID();
	return open;
}

void SetHierarchyNodeOpen(const String& key, const char* nodeId, bool open)
{
	ImGui::PushID(key.c_str());
	ImGui::TreeNodeSetOpen(ImGui::GetID(nodeId), open);
	ImGui::PopID();
}

void SetHierarchyDescendantsOpen(const GameObject::Ptr& parent, const char* nodeId, bool open,
                                 const std::function<String(const GameObject::Ptr&)>& keyForObject)
{
	if (!parent)
	{
		return;
	}
	for (const GameObject::Ptr& child : parent->Children())
	{
		const String key = keyForObject(child);
		ImGui::PushID(key.c_str());
		ImGui::TreeNodeSetOpen(ImGui::GetID(nodeId), open);
		ImGui::PopID();
		SetHierarchyDescendantsOpen(child, nodeId, open, keyForObject);
	}
}

bool DrawHierarchySearchField(std::array<char, 257>& searchText, Float32 trailingWidth = 0.f, bool requestFocus = false)
{
	if (requestFocus)
	{
		ImGui::SetKeyboardFocusHere();
	}
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput &&
	    (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper) && ImGui::IsKeyPressed(ImGuiKey_F))
	{
		ImGui::SetKeyboardFocusHere();
	}
	ImGui::SetNextItemWidth(std::max(1.f, ImGui::GetContentRegionAvail().x - trailingWidth));
	ImGui::InputTextWithHint("##HierarchySearch", "Search", searchText.data(), searchText.size(),
	                         ImGuiInputTextFlags_EscapeClearsAll);
	ImGui::SetItemTooltip("Search Hierarchy (Ctrl+F) or filter by component with t:Type");
	return ImGui::IsItemActive();
}

void AutoScrollHierarchyWhileDragging(Float32 contentTop)
{
	if (!ImGui::GetDragDropPayload() || !ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows))
	{
		return;
	}
	const ImGuiIO& input = ImGui::GetIO();
	const Float32 contentBottom =
	    ImGui::GetWindowPos().y + ImGui::GetWindowHeight() - ImGui::GetStyle().WindowPadding.y;
	constexpr Float32 edgeSize = 48.f;
	constexpr Float32 maximumSpeed = 720.f;
	const Float32 timeStep = std::clamp(input.DeltaTime, 0.f, 0.05f);
	Float32 scrollDelta = 0.f;
	if (input.MousePos.y < contentTop + edgeSize)
	{
		const Float32 proximity = std::clamp((contentTop + edgeSize - input.MousePos.y) / edgeSize, 0.f, 1.f);
		scrollDelta = -maximumSpeed * proximity * timeStep;
	}
	else if (input.MousePos.y > contentBottom - edgeSize)
	{
		const Float32 proximity = std::clamp((input.MousePos.y - (contentBottom - edgeSize)) / edgeSize, 0.f, 1.f);
		scrollDelta = maximumSpeed * proximity * timeStep;
	}
	if (scrollDelta != 0.f)
	{
		ImGui::SetScrollY(ImGui::GetScrollY() + scrollDelta);
	}
}

void DrawEyeGlyph(ImDrawList* drawList, ImVec2 center, Float32 size, bool visible, ImU32 color)
{
	const Float32 halfWidth = size * 0.43f;
	const Float32 halfHeight = size * 0.27f;
	drawList->AddBezierCubic({center.x - halfWidth, center.y}, {center.x - halfWidth * 0.5f, center.y - halfHeight},
	                         {center.x + halfWidth * 0.5f, center.y - halfHeight}, {center.x + halfWidth, center.y},
	                         color, 1.3f, 12);
	drawList->AddBezierCubic({center.x + halfWidth, center.y}, {center.x + halfWidth * 0.5f, center.y + halfHeight},
	                         {center.x - halfWidth * 0.5f, center.y + halfHeight}, {center.x - halfWidth, center.y},
	                         color, 1.3f, 12);
	if (visible)
	{
		drawList->AddCircle(center, size * 0.12f, color, 10, 1.2f);
		drawList->AddCircleFilled(center, size * 0.055f, color, 8);
	}
	else
	{
		drawList->AddLine({center.x - size * 0.42f, center.y + size * 0.39f},
		                  {center.x + size * 0.42f, center.y - size * 0.39f}, color, 1.6f);
	}
}

void DrawPickGlyph(ImDrawList* drawList, ImVec2 center, Float32 size, bool pickable, ImU32 color)
{
	const ImVec2 points[]{
	    {center.x - size * 0.23f, center.y + size * 0.42f}, {center.x - size * 0.18f, center.y - size * 0.42f},
	    {center.x - size * 0.04f, center.y - size * 0.48f}, {center.x + size * 0.02f, center.y - size * 0.05f},
	    {center.x + size * 0.14f, center.y - size * 0.27f}, {center.x + size * 0.27f, center.y - size * 0.19f},
	    {center.x + size * 0.15f, center.y + size * 0.10f}, {center.x + size * 0.29f, center.y + size * 0.02f},
	    {center.x + size * 0.38f, center.y + size * 0.14f}, {center.x + size * 0.12f, center.y + size * 0.43f}};
	drawList->AddPolyline(points, static_cast<Int32>(std::size(points)), color, ImDrawFlags_Closed, 1.35f);
	if (!pickable)
	{
		drawList->AddLine({center.x - size * 0.45f, center.y + size * 0.45f},
		                  {center.x + size * 0.45f, center.y - size * 0.45f}, color, 1.6f);
	}
}

ImRect SceneRowControlRect(const ImRect& row, Size index)
{
	const Float32 size = std::max(0.f, row.GetHeight());
	const Float32 x = row.Max.x - size * static_cast<Float32>(2 - index);
	return {{x, row.Min.y}, {x + size, row.Max.y}};
}

bool DrawSceneRowControl(const char* id, const ImRect& rect, bool eye, bool enabled, const char* tooltip)
{
	if (rect.GetWidth() <= 0.f)
	{
		return false;
	}
	ImGui::PushID(id);
	const ImGuiID buttonId = ImGui::GetID("##SceneRowControl");
	bool hovered = false;
	bool held = false;
	const bool clicked = ImGui::ItemAdd(rect, buttonId) && ImGui::ButtonBehavior(rect, buttonId, &hovered, &held);
	const ImU32 color = ImGui::GetColorU32(hovered ? ImGuiCol_Text : ImGuiCol_TextDisabled);
	const ImVec2 center{(rect.Min.x + rect.Max.x) * 0.5f, (rect.Min.y + rect.Max.y) * 0.5f};
	if (eye)
	{
		DrawEyeGlyph(ImGui::GetWindowDrawList(), center, std::min(16.f, rect.GetHeight() - 3.f), enabled, color);
	}
	else
	{
		DrawPickGlyph(ImGui::GetWindowDrawList(), center, std::min(16.f, rect.GetHeight() - 3.f), enabled, color);
	}
	if (hovered)
	{
		ImGui::SetTooltip("%s%s", tooltip,
		                  ImGui::GetIO().KeyAlt ? " (Alt: this object only)" : " (including children)");
	}
	ImGui::PopID();
	return clicked;
}
} // namespace

void EditorHierarchy::UpdateDragExpansionTracking()
{
	if (ImGui::GetDragDropPayload())
	{
		if (!hierarchyDragWasActive)
		{
			dragExpandedNodes.clear();
			hierarchyDragDropSucceeded = false;
			hierarchyDragWasActive = true;
		}
		return;
	}

	if (hierarchyDragWasActive)
	{
		if (!hierarchyDragDropSucceeded)
		{
			for (const DragExpandedNode& node : dragExpandedNodes)
			{
				SetHierarchyNodeOpen(node.key, node.nodeId.c_str(), false);
			}
		}
		dragExpandedNodes.clear();
		hierarchyDragWasActive = false;
		hierarchyDragDropSucceeded = false;
	}
}

void EditorHierarchy::RecordDragAutoExpandedNode(const String& key, const char* nodeId)
{
	if (!hierarchyDragWasActive || !nodeId)
	{
		return;
	}
	const auto found =
	    std::find_if(dragExpandedNodes.begin(), dragExpandedNodes.end(),
	                 [&](const DragExpandedNode& node) { return node.key == key && node.nodeId == nodeId; });
	if (found == dragExpandedNodes.end())
	{
		dragExpandedNodes.push_back({key, nodeId});
	}
}

void EditorHierarchy::MarkDragDropSucceeded()
{
	if (hierarchyDragWasActive)
	{
		hierarchyDragDropSucceeded = true;
	}
}

namespace
{
bool IsHierarchyAssetDropSession(const EditorDragSession& session)
{
	return !session.sources.empty() &&
	       std::all_of(session.sources.begin(), session.sources.end(),
	                   [](const EditorDragSource& source)
	                   {
		                   const auto& entry = source.identity;
		                   return !source.componentId && entry.kind == EditorSelectionKind::Asset &&
		                          entry.assetRole == EditorAssetSelectionRole::Source && !entry.assetLocalFileId &&
		                          entry.assetGuid && !entry.IsMissing();
	                   });
}

std::optional<HierarchyDropZone>
DrawHierarchyRowDropFeedback(const ImRect& rect, ResourceId documentId, bool playSession,
                             const std::function<ResourceId(ResourceId)>& parentOf, bool allowDrop,
                             const std::function<void(const EditorDragSession&, HierarchyDropZone)>& onDrop,
                             const EditorHierarchy::InputAction& inputAction, bool allowReorder = true)
{
	if (!allowDrop || !ImGui::GetDragDropPayload())
	{
		return std::nullopt;
	}
	if (!ImGui::BeginDragDropTargetCustom(rect, ImGui::GetID("##hierarchyDropTarget")))
	{
		return std::nullopt;
	}
	std::optional<HierarchyDropZone> zone;
	if (const ImGuiPayload* payload =
	        ImGui::AcceptDragDropPayload(editorDragSessionPayloadType, ImGuiDragDropFlags_AcceptNoDrawDefaultRect |
	                                                                       ImGuiDragDropFlags_AcceptBeforeDelivery))
	{
		auto session = DecodeEditorDragPayload(payload->DataType, payload->Data, static_cast<Size>(payload->DataSize));
		if (session && (NormalizeHierarchyDragSources(session.value, documentId, playSession, parentOf) ||
		                (onDrop && IsHierarchyAssetDropSession(session.value))))
		{
			HierarchyDropZone classified;
			if (inputAction)
			{
				const Float32 mouseY = ImGui::GetIO().MousePos.y;
				const auto quantizeDistance = [](Float32 distance)
				{ return static_cast<UInt32>(std::clamp(std::ceil(std::max(0.f, distance) * 16.f), 0.f, 4095.f)); };
				const UInt32 distanceToTop = quantizeDistance(mouseY - rect.Min.y);
				const UInt32 distanceToBottom = quantizeDistance(rect.Max.y - mouseY);
				const UInt32 state = (1u << 24) | (distanceToTop << 12) | distanceToBottom;
				auto managedZone = inputAction(state);
				classified = managedZone && managedZone.value >= 1 && managedZone.value <= 3
				                 ? static_cast<HierarchyDropZone>(managedZone.value - 1)
				                 : ClassifyHierarchyDropZone(mouseY, rect.Min.y, rect.Max.y);
			}
			else
			{
				classified = ClassifyHierarchyDropZone(ImGui::GetIO().MousePos.y, rect.Min.y, rect.Max.y);
			}
			if (allowReorder || classified == HierarchyDropZone::Into)
			{
				zone = classified;
				if (onDrop && ClaimEditorDragDropDelivery(payload))
				{
					onDrop(session.value, *zone);
				}
				if (*zone == HierarchyDropZone::Into)
				{
					ImGui::GetWindowDrawList()->AddRectFilled(rect.Min, rect.Max,
					                                          ImGui::GetColorU32(ImGuiCol_DragDropTarget, 0.22f), 2.0f);
				}
				else
				{
					const float y = *zone == HierarchyDropZone::Above ? rect.Min.y + 1.0f : rect.Max.y - 1.0f;
					ImGui::GetWindowDrawList()->AddLine({rect.Min.x, y}, {rect.Max.x, y},
					                                    ImGui::GetColorU32(ImGuiCol_DragDropTarget), 2.0f);
				}
			}
		}
	}
	ImGui::EndDragDropTarget();
	return zone;
}

void DrawHierarchyRootDropFeedback(ResourceId documentId, bool playSession,
                                   const std::function<ResourceId(ResourceId)>& parentOf, bool allowDrop,
                                   const std::function<void(const EditorDragSession&, HierarchyDropZone)>& onDrop)
{
	if (!allowDrop || !ImGui::GetDragDropPayload())
	{
		return;
	}
	const ImVec2 min = ImGui::GetCursorScreenPos();
	const ImRect work = ImGui::GetCurrentWindow()->WorkRect;
	const ImRect rect(min, work.Max);
	if (rect.GetHeight() < 2.0f || !ImGui::BeginDragDropTargetCustom(rect, ImGui::GetID("##hierarchyRootDropTarget")))
	{
		return;
	}
	if (const ImGuiPayload* payload =
	        ImGui::AcceptDragDropPayload(editorDragSessionPayloadType, ImGuiDragDropFlags_AcceptNoDrawDefaultRect |
	                                                                       ImGuiDragDropFlags_AcceptBeforeDelivery))
	{
		auto session = DecodeEditorDragPayload(payload->DataType, payload->Data, static_cast<Size>(payload->DataSize));
		if (session && (NormalizeHierarchyDragSources(session.value, documentId, playSession, parentOf) ||
		                (onDrop && IsHierarchyAssetDropSession(session.value))))
		{
			if (onDrop && ClaimEditorDragDropDelivery(payload))
			{
				onDrop(session.value, HierarchyDropZone::Into);
			}
			ImGui::GetWindowDrawList()->AddRectFilled(rect.Min, rect.Max,
			                                          ImGui::GetColorU32(ImGuiCol_DragDropTarget, 0.35f));
			ImGui::GetWindowDrawList()->AddText({rect.Min.x + 8.0f, rect.Min.y + 5.0f},
			                                    ImGui::GetColorU32(ImGuiCol_Text), "Move to Scene Root");
		}
	}
	ImGui::EndDragDropTarget();
}
} // namespace

Result<void> EditorHierarchy::Select(const Scene& scene, GameObject::Ptr node)
{
	auto id = scene.PersistentId(node);
	if (!id)
	{
		return Result<void>::Failure(id.error);
	}
	selected = id.value;
	return {};
}

Result<void> EditorHierarchy::SelectChildren(const Scene& scene, EditorSelectionContext& selection,
                                             ResourceId documentId, bool playSession)
{
	if (selection.entries.empty())
	{
		return Result<void>::Failure("Select one or more GameObjects first");
	}
	Vector<EditorSelectionEntry> children = selection.entries;
	std::function<Result<void>(const GameObject::Ptr&)> visit = [&](const GameObject::Ptr& object) -> Result<void>
	{
		for (const auto& child : object->Children())
		{
			auto id = scene.PersistentId(child);
			if (!id)
			{
				return Result<void>::Failure(id.error);
			}
			EditorSelectionEntry selectedChild;
			selectedChild.kind = EditorSelectionKind::GameObject;
			selectedChild.documentId = documentId;
			selectedChild.objectId = id.value;
			selectedChild.playSession = playSession;
			if (std::none_of(children.begin(), children.end(),
			                 [&](const auto& existing) { return existing.SameIdentity(selectedChild); }))
			{
				children.push_back(std::move(selectedChild));
			}
			auto descendants = visit(child);
			if (!descendants)
			{
				return descendants;
			}
		}
		return {};
	};
	for (const auto& entry : selection.entries)
	{
		if (entry.kind != EditorSelectionKind::GameObject || entry.documentId != documentId ||
		    entry.playSession != playSession || entry.IsMissing())
		{
			return Result<void>::Failure("Select GameObjects in the active Hierarchy first");
		}
		auto object = scene.GameObjectById(entry.objectId);
		if (!object)
		{
			return Result<void>::Failure(object.error);
		}
		auto descendants = visit(object.value);
		if (!descendants)
		{
			return descendants;
		}
	}
	if (!selection.SelectEntries(std::move(children)))
	{
		return Result<void>::Failure("The current selection cannot be changed yet");
	}
	selected = selection.PrimaryEntry() ? selection.PrimaryEntry()->objectId : ResourceId{};
	return {};
}

Result<void> EditorHierarchy::SelectChildren(const PrefabAsset& asset, EditorSelectionContext& selection,
                                             ResourceId documentId)
{
	if (selection.entries.empty() || !asset.Root())
	{
		return Result<void>::Failure("Select one or more GameObjects in the Prefab Hierarchy first");
	}
	Vector<EditorSelectionEntry> children = selection.entries;
	std::function<void(const GameObject::Ptr&)> visit = [&](const GameObject::Ptr& object)
	{
		for (const auto& child : object->Children())
		{
			EditorSelectionEntry selectedChild;
			selectedChild.kind = EditorSelectionKind::GameObject;
			selectedChild.documentId = documentId;
			selectedChild.objectId = child->Id();
			if (std::none_of(children.begin(), children.end(),
			                 [&](const auto& existing) { return existing.SameIdentity(selectedChild); }))
			{
				children.push_back(std::move(selectedChild));
			}
			visit(child);
		}
	};
	for (const auto& entry : selection.entries)
	{
		if (entry.kind != EditorSelectionKind::GameObject || entry.documentId != documentId || entry.playSession ||
		    entry.IsMissing())
		{
			return Result<void>::Failure("Select GameObjects in the active Prefab Hierarchy first");
		}
		GameObject::Ptr parent;
		std::function<void(const GameObject::Ptr&)> find = [&](const GameObject::Ptr& object)
		{
			if (!object || parent)
			{
				return;
			}
			if (object->Id() == entry.objectId)
			{
				parent = object;
				return;
			}
			for (const auto& child : object->Children())
			{
				find(child);
			}
		};
		find(asset.Root());
		if (!parent)
		{
			return Result<void>::Failure("A selected GameObject no longer exists in the Prefab");
		}
		visit(parent);
	}
	if (!selection.SelectEntries(std::move(children)))
	{
		return Result<void>::Failure("The current selection cannot be changed yet");
	}
	selected = selection.PrimaryEntry() ? selection.PrimaryEntry()->objectId : ResourceId{};
	return {};
}

Result<void> EditorHierarchy::InvertSelection(const Scene& scene, EditorSelectionContext& selection,
                                              ResourceId documentId, bool playSession)
{
	Vector<EditorSelectionEntry> inverted;
	std::function<Result<void>(const GameObject::Ptr&)> visit = [&](const GameObject::Ptr& object) -> Result<void>
	{
		if (!object)
		{
			return {};
		}
		auto id = scene.PersistentId(object);
		if (!id)
		{
			return Result<void>::Failure(id.error);
		}
		EditorSelectionEntry entry;
		entry.kind = EditorSelectionKind::GameObject;
		entry.documentId = documentId;
		entry.objectId = id.value;
		entry.playSession = playSession;
		if (!selection.Contains(entry))
		{
			inverted.push_back(entry);
		}
		for (const auto& child : object->Children())
		{
			auto visited = visit(child);
			if (!visited)
			{
				return visited;
			}
		}
		return {};
	};
	for (const auto& root : scene.RootGameObjects())
	{
		auto visited = visit(root);
		if (!visited)
		{
			return visited;
		}
	}
	if (!selection.SelectEntries(std::move(inverted)))
	{
		return Result<void>::Failure("The current selection cannot be changed yet");
	}
	selected = selection.PrimaryEntry() ? selection.PrimaryEntry()->objectId : ResourceId{};
	return {};
}

Result<void> EditorHierarchy::InvertSelection(const PrefabAsset& asset, EditorSelectionContext& selection,
                                              ResourceId documentId)
{
	if (!asset.Root())
	{
		return Result<void>::Failure("The active Prefab has no root GameObject");
	}
	Vector<EditorSelectionEntry> inverted;
	std::function<void(const GameObject::Ptr&)> visit = [&](const GameObject::Ptr& object)
	{
		if (!object)
		{
			return;
		}
		EditorSelectionEntry entry;
		entry.kind = EditorSelectionKind::GameObject;
		entry.documentId = documentId;
		entry.objectId = object->Id();
		if (!selection.Contains(entry))
		{
			inverted.push_back(entry);
		}
		for (const auto& child : object->Children())
		{
			visit(child);
		}
	};
	visit(asset.Root());
	if (!selection.SelectEntries(std::move(inverted)))
	{
		return Result<void>::Failure("The current selection cannot be changed yet");
	}
	selected = selection.PrimaryEntry() ? selection.PrimaryEntry()->objectId : ResourceId{};
	return {};
}

Result<void> EditorHierarchy::Select(const PrefabAsset& asset, GameObject::Ptr node)
{
	if (!node || !asset.Root())
	{
		return Result<void>::Failure("Select a valid GameObject in the Prefab hierarchy");
	}
	std::function<bool(const GameObject::Ptr&)> contains = [&](const GameObject::Ptr& candidate)
	{
		if (candidate == node)
		{
			return true;
		}
		for (const auto& child : candidate->Children())
		{
			if (contains(child))
			{
				return true;
			}
		}
		return false;
	};
	if (!contains(asset.Root()))
	{
		return Result<void>::Failure("GameObject does not belong to the Prefab hierarchy");
	}
	selected = node->Id();
	return {};
}

void EditorHierarchy::ClearSelection()
{
	selected = {};
	pendingSelectionClick.Cancel();
}

bool EditorHierarchy::SceneObjectVisible(ResourceId id) const
{
	return sceneViewState.SceneObjectVisible(id);
}

bool EditorHierarchy::SceneObjectPickable(ResourceId id) const
{
	return sceneViewState.SceneObjectPickable(id);
}

void EditorHierarchy::SetDefaultParent(ResourceId documentId, ResourceId objectId)
{
	sceneViewState.SetDefaultParent(documentId, objectId);
}

void EditorHierarchy::ClearDefaultParent()
{
	sceneViewState.ClearDefaultParent();
}

ResourceId EditorHierarchy::DefaultParent(const Scene& scene, ResourceId documentId) const
{
	return sceneViewState.DefaultParent(scene, documentId);
}

void EditorHierarchy::ToggleSceneObjectVisibility(Scene& scene, const GameObject::Ptr& object, bool onlyThisObject)
{
	sceneViewState.ToggleSceneObjectVisibility(scene, object, onlyThisObject);
}

void EditorHierarchy::ToggleSceneObjectsVisibility(Scene& scene, const Vector<GameObject::Ptr>& objects,
                                                   bool onlyThisObject)
{
	sceneViewState.ToggleSceneObjectsVisibility(scene, objects, onlyThisObject);
}

void EditorHierarchy::ToggleSceneObjectPickability(Scene& scene, const GameObject::Ptr& object, bool onlyThisObject)
{
	sceneViewState.ToggleSceneObjectPickability(scene, object, onlyThisObject);
}

void EditorHierarchy::ToggleSceneObjectsPickability(Scene& scene, const Vector<GameObject::Ptr>& objects,
                                                    bool onlyThisObject)
{
	sceneViewState.ToggleSceneObjectsPickability(scene, objects, onlyThisObject);
}

Vector<ResourceId> EditorHierarchy::SceneVisibilityExclusions(const Scene& scene) const
{
	return sceneViewState.SceneVisibilityExclusions(scene);
}

String EditorHierarchy::SerializeSceneViewOverrides(const Scene& scene) const
{
	return sceneViewState.SerializeSceneViewOverrides(scene);
}

Result<void> EditorHierarchy::RestoreSceneViewOverrides(Scene& scene, const String& text)
{
	return sceneViewState.RestoreSceneViewOverrides(scene, text);
}

Result<GameObject::Ptr> EditorHierarchy::SelectedGameObject(const Scene& scene) const
{
	if (!selected)
	{
		return Result<GameObject::Ptr>::Failure("No node selected");
	}
	return scene.GameObjectById(selected);
}

Result<GameObject::Ptr> EditorHierarchy::SelectedGameObject(const PrefabAsset& asset) const
{
	if (!selected || !asset.Root())
	{
		return Result<GameObject::Ptr>::Failure("No Prefab GameObject selected");
	}
	std::function<GameObject::Ptr(const GameObject::Ptr&)> find = [&](const GameObject::Ptr& object)
	{
		if (object->Id() == selected)
		{
			return object;
		}
		for (const auto& child : object->Children())
		{
			auto result = find(child);
			if (result)
			{
				return result;
			}
		}
		return GameObject::Ptr{};
	};
	auto object = find(asset.Root());
	return object ? Result<GameObject::Ptr>::Success(std::move(object))
	              : Result<GameObject::Ptr>::Failure("Selected Prefab GameObject no longer exists");
}

Result<bool> EditorHierarchy::Draw(PrefabAsset& asset, bool* open, EditorSelectionContext* selection,
                                   ResourceId documentId, UInt64 documentRevision)
{
	(void)documentRevision;
	if (open && !*open)
	{
		return Result<bool>::Success(false);
	}
	if (!asset.Root())
	{
		return Result<bool>::Failure("PrefabAsset has no root GameObject");
	}
	ImGui::Begin("Hierarchy", open);
	ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, 14.f);
	UpdateDragExpansionTracking();
	const bool searchFieldActive = DrawHierarchySearchField(searchText, 0.f, ConsumeSearchFocusRequest());
	AutoScrollHierarchyWhileDragging(ImGui::GetCursorScreenPos().y);
	const String currentSearch(searchText.data());
	const bool typeOnly =
	    currentSearch.size() > 2 && (currentSearch.compare(0, 2, "t:") == 0 || currentSearch.compare(0, 2, "T:") == 0);
	const String filterText = typeOnly ? currentSearch.substr(2)
	                                   : (currentSearch == "t:" || currentSearch == "T:" ? String{} : currentSearch);
	ImGuiTextFilter hierarchyFilter(filterText.c_str());
	const bool filtering = !filterText.empty();
	const bool expandFilteredBranches =
	    filtering && (currentSearch != previousSearchText || documentId != previousSearchDocument);
	previousSearchText = currentSearch;
	previousSearchDocument = documentId;
	Map<String, bool> searchMatches;
	Map<String, bool> directMatches;
	if (filtering)
	{
		BuildPrefabSearchMatches(asset.Root(), hierarchyFilter, typeOnly, searchMatches, directMatches);
	}
	directSearchMatches = std::move(directMatches);
	directSearchQuery = currentSearch;
	directSearchDocument = documentId;
	if (!ImGui::GetDragDropPayload())
	{
		dragHoverTarget = {};
	}
	if (selection && selection->MissingCount())
	{
		ImGui::TextDisabled("%zu selected object(s) no longer exist", selection->MissingCount());
	}
	pendingClickHovered = false;
	pointerOverHierarchyRow = false;
	if (renameClickCandidate && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
	    ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows))
	{
		renameClickCandidate = {};
		renameClickReleasedAt = -1.0;
	}
	Vector<EditorSelectionEntry> visibleRows;
	AppendVisibleRows(asset.Root(), documentId, visibleRows, "##gameObject", searchMatches, filtering,
	                  expandFilteredBranches);
	visibleSelectionRows = visibleRows;
	const ImGuiID focusedHierarchyItem = ImGui::GetFocusID();
	const bool hierarchyRowFocused =
	    focusedHierarchyItem != 0 &&
	    std::find(hierarchyRowIds.begin(), hierarchyRowIds.end(), focusedHierarchyItem) != hierarchyRowIds.end();
	hierarchyRowIds.clear();
	const bool hierarchyCommandFocused = selection && hierarchyRowFocused &&
	                                     ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
	                                     !ImGui::GetIO().WantTextInput;
	const bool hierarchyWindowFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
	const bool hierarchyKeyboardFocused = hierarchyRowFocused && hierarchyWindowFocused;
	UInt32 inputCapabilities = hierarchyKeyboardFocused ? (1u << 31) | 0x0ff0u : 0;
	if (searchFieldActive && hierarchyWindowFocused)
	{
		inputCapabilities |= (1u << 30) | 0xc000u;
	}
	if (hierarchyCommandFocused && !visibleRows.empty())
	{
		inputCapabilities |= 1u;
	}
	if (hierarchyCommandFocused && !selection->entries.empty())
	{
		inputCapabilities |= 2u | 4u | 8u;
	}
	bool managedInput = false;
	UInt32 inputCommand = 0;
	UInt32 inputModifiers = 0;
	if (inputAction)
	{
		auto input = inputAction(inputCapabilities);
		if (input)
		{
			managedInput = true;
			const UInt32 action = input.value & 0xffffu;
			if (action > 0 && action <= 16 && (inputCapabilities & (1u << (action - 1))) != 0)
			{
				inputCommand = action;
				inputModifiers = input.value & 0x30000u;
			}
		}
	}
	if (selection &&
	    (managedInput
	         ? inputCommand == 1
	         : hierarchyCommandFocused && !visibleRows.empty() && (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper) &&
	               ImGui::IsKeyPressed(ImGuiKey_A, false)) &&
	    selection->SelectEntries(visibleRows))
	{
		SetLegacySelected(selection, selected);
	}
	const ImGuiIO& hierarchyInput = ImGui::GetIO();
	const bool keyDown = managedInput ? inputCommand == 5 : ImGui::IsKeyPressed(ImGuiKey_DownArrow, false);
	const bool keyUp = managedInput ? inputCommand == 6 : ImGui::IsKeyPressed(ImGuiKey_UpArrow, false);
	const bool keyHome = managedInput ? inputCommand == 7 : ImGui::IsKeyPressed(ImGuiKey_Home, false);
	const bool keyEnd = managedInput ? inputCommand == 8 : ImGui::IsKeyPressed(ImGuiKey_End, false);
	const bool keyPageDown = managedInput ? inputCommand == 9 : ImGui::IsKeyPressed(ImGuiKey_PageDown, false);
	const bool keyPageUp = managedInput ? inputCommand == 10 : ImGui::IsKeyPressed(ImGuiKey_PageUp, false);
	const bool keyLeft = managedInput ? inputCommand == 11 : ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false);
	const bool keyRight = managedInput ? inputCommand == 12 : ImGui::IsKeyPressed(ImGuiKey_RightArrow, false);
	const bool searchNavigationKey =
	    managedInput ? inputCommand == 15 || inputCommand == 16 : searchFieldActive && (keyUp || keyDown);
	const bool keyboardNavigation = managedInput ? (inputCommand >= 5 && inputCommand <= 12) || searchNavigationKey
	                                             : ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
	                                                   (!hierarchyInput.WantTextInput || searchNavigationKey) &&
	                                                   (hierarchyRowFocused || searchNavigationKey);
	const bool inputShift = managedInput ? (inputModifiers & (1u << 16)) != 0 : hierarchyInput.KeyShift;
	const bool inputAlt = managedInput ? (inputModifiers & (1u << 17)) != 0 : hierarchyInput.KeyAlt;
	if (keyboardNavigation)
	{
		if (searchNavigationKey)
		{
			EnsureHierarchySelectionVisible(visibleRows, selection, documentId, selected, keyboardFocusTarget);
		}
		else if (keyDown)
		{
			NavigateHierarchySelection(visibleRows, selection, selected, 1, inputShift, keyboardFocusTarget);
		}
		else if (keyUp)
		{
			NavigateHierarchySelection(visibleRows, selection, selected, -1, inputShift, keyboardFocusTarget);
		}
		else if (keyHome || keyEnd)
		{
			NavigateHierarchySelectionToEdge(visibleRows, selection, selected, keyEnd, inputShift, keyboardFocusTarget);
		}
		else if (keyPageDown || keyPageUp)
		{
			const Int32 pageStep = static_cast<Int32>(
			    std::max(1.f, std::floor(ImGui::GetContentRegionAvail().y / ImGui::GetFrameHeight())));
			const Int32 offset = keyPageDown ? pageStep : -pageStep;
			NavigateHierarchySelectionByOffset(visibleRows, selection, selected, offset, inputShift,
			                                   keyboardFocusTarget);
		}
		else if (keyLeft || keyRight)
		{
			const bool expand = keyRight;
			const auto* primary = selection ? selection->PrimaryEntry() : nullptr;
			const ResourceId activeId =
			    primary && primary->kind == EditorSelectionKind::GameObject && primary->documentId == documentId
			        ? primary->objectId
			        : selected;
			std::function<GameObject::Ptr(const GameObject::Ptr&, ResourceId)> findObject =
			    [&](const GameObject::Ptr& current, ResourceId targetId) -> GameObject::Ptr
			{
				if (!current)
				{
					return {};
				}
				if (current->Id() == targetId)
				{
					return current;
				}
				for (const auto& child : current->Children())
				{
					auto match = findObject(child, targetId);
					if (match)
					{
						return match;
					}
				}
				return {};
			};
			if (selection && selection->entries.size() > 1)
			{
				for (const EditorSelectionEntry& entry : selection->entries)
				{
					if (entry.kind != EditorSelectionKind::GameObject || entry.documentId != documentId ||
					    entry.IsMissing())
					{
						continue;
					}
					auto selectedObject = findObject(asset.Root(), entry.objectId);
					if (selectedObject && !selectedObject->Children().empty() && !filtering)
					{
						const String key = selectedObject->Id().ToString();
						const bool nodeOpen = IsHierarchyNodeOpen(key, "##gameObject");
						if (nodeOpen != expand)
						{
							SetHierarchyNodeOpen(key, "##gameObject", expand);
							if (inputAlt)
							{
								SetHierarchyDescendantsOpen(selectedObject, "##gameObject", expand,
								                            [](const GameObject::Ptr& child)
								                            { return child->Id().ToString(); });
							}
						}
					}
				}
			}
			else
			{
				auto object = findObject(asset.Root(), activeId);
				if (object)
				{
					const String key = object->Id().ToString();
					const auto children = object->Children();
					const bool nodeOpen = IsHierarchyNodeOpen(key, "##gameObject");
					if (expand && !children.empty() && !nodeOpen && !filtering)
					{
						SetHierarchyNodeOpen(key, "##gameObject", true);
						if (inputAlt)
						{
							SetHierarchyDescendantsOpen(object, "##gameObject", true, [](const GameObject::Ptr& child)
							                            { return child->Id().ToString(); });
						}
					}
					else if (expand)
					{
						const auto current =
						    std::find_if(visibleRows.begin(), visibleRows.end(),
						                 [&](const EditorSelectionEntry& row) { return row.objectId == activeId; });
						for (auto row = current == visibleRows.end() ? visibleRows.end() : std::next(current);
						     row != visibleRows.end(); ++row)
						{
							auto candidate = findObject(asset.Root(), row->objectId);
							if (candidate && !candidate->Children().empty())
							{
								SelectHierarchyEntry(*row, visibleRows, selection, selected, false,
								                     keyboardFocusTarget);
								break;
							}
						}
					}
					else if (!expand)
					{
						if (!children.empty() && nodeOpen && !filtering)
						{
							SetHierarchyNodeOpen(key, "##gameObject", false);
							if (inputAlt)
							{
								SetHierarchyDescendantsOpen(object, "##gameObject", false,
								                            [](const GameObject::Ptr& child)
								                            { return child->Id().ToString(); });
							}
						}
						else if (auto parent = object->Parent())
						{
							const EditorSelectionEntry parentEntry = GameObjectSelection(documentId, parent->Id());
							SelectHierarchyEntry(parentEntry, visibleRows, selection, selected, false,
							                     keyboardFocusTarget);
						}
					}
				}
			}
		}
	}
	std::function<void(const GameObject::Ptr&)> draw = [&](const GameObject::Ptr& object)
	{
		const ResourceId id = object->Id();
		const String key = id.ToString();
		if (filtering)
		{
			const auto match = searchMatches.find(key);
			if (match == searchMatches.end() || !match->second)
			{
				return;
			}
		}
		const auto name = object->Name();
		const auto children = object->Children();
		ImGui::PushID(key.c_str());
		const String label = name && !name.value.empty() ? name.value : String("GameObject ") + key.substr(0, 8);
		const bool hasContent = !children.empty();
		const bool hasVisibleChildren =
		    filtering ? std::any_of(children.begin(), children.end(),
		                            [&](const auto& child)
		                            {
			                            const auto match = searchMatches.find(child->Id().ToString());
			                            return match != searchMatches.end() && match->second;
		                            })
		              : hasContent;
		ImGuiTreeNodeFlags flags =
		    ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick;
		if (!hasVisibleChildren)
		{
			flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
		}
		const auto entry = GameObjectSelection(documentId, id);
		if (selection ? selection->Contains(entry) : selected == id)
		{
			flags |= ImGuiTreeNodeFlags_Selected;
		}
		const auto active = object->ActiveInHierarchy();
		const ImVec2 mousePosition = ImGui::GetIO().MousePos;
		const ImVec2 rowStart = ImGui::GetCursorScreenPos();
		const bool hoveringIndentedContent = mousePosition.x >= rowStart.x + ImGui::GetTreeNodeToLabelSpacing();
		const bool nodeOpen = IsHierarchyNodeOpen(key, "##gameObject");
		const bool autoExpand = hasContent && dragHoverTarget == id && hoveringIndentedContent &&
		                        mousePosition.x == dragHoverPosition.x && mousePosition.y == dragHoverPosition.y &&
		                        ImGui::GetTime() - dragHoverStartedAt > 0.7;
		if (autoExpand && !nodeOpen)
		{
			RecordDragAutoExpandedNode(key, "##gameObject");
		}
		if (autoExpand || (filtering && expandFilteredBranches && hasVisibleChildren))
		{
			ImGui::SetNextItemOpen(true, ImGuiCond_Always);
		}
		if (active && !active.value)
		{
			ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.45f);
		}
		const bool open = Icons::TreeNode("##gameObject", flags, Icons::ForObject(object, object == asset.Root()),
		                                  label.c_str(), 18.f, 0.f);
		hierarchyRowIds.push_back(ImGui::GetItemID());
		const bool recursivelyToggleDescendants = ImGui::IsItemToggledOpen() && ImGui::GetIO().KeyAlt;
		const ImRect rowRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
		if (keyboardFocusTarget == id)
		{
			ImGui::SetScrollHereY(0.5f);
			keyboardFocusTarget = {};
		}
		pointerOverHierarchyRow |= ImGui::IsMouseHoveringRect(rowRect.Min, rowRect.Max, false);
		if (active && !active.value)
		{
			ImGui::PopStyleVar();
		}
		if (ImGui::IsItemClicked())
		{
			if (selection)
			{
				bool control = ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper;
				bool shift = ImGui::GetIO().KeyShift;
				if (inputAction)
				{
					auto click = inputAction(1u << 29);
					if (click && (click.value & (1u << 18)) != 0)
					{
						control = (click.value & 1u) != 0;
						shift = (click.value & 2u) != 0;
					}
				}
				pendingSelectionClick.Begin(entry, visibleRows, control, shift, selection->revision);
			}
			else
			{
				selected = id;
			}
		}
		if (ImGui::BeginDragDropSource())
		{
			const auto drag = selection ? BeginHierarchyDragSession(*selection, entry, visibleRows)
			                            : BeginEditorDragSession({entry}, 0);
			if (drag)
			{
				ImGui::SetDragDropPayload(editorDragSessionPayloadType, &drag.value, sizeof(drag.value));
			}
			ImGui::TextUnformatted(label.c_str());
			ImGui::EndDragDropSource();
		}
		auto parentOf = [&](ResourceId objectId)
		{
			std::function<GameObject::Ptr(const GameObject::Ptr&)> find = [&](const GameObject::Ptr& current)
			{
				if (!current)
				{
					return GameObject::Ptr{};
				}
				if (current->Id() == objectId)
				{
					return current;
				}
				for (const auto& child : current->Children())
				{
					auto found = find(child);
					if (found)
					{
						return found;
					}
				}
				return GameObject::Ptr{};
			};
			auto found = find(asset.Root());
			auto parent = found ? found->Parent() : GameObject::Ptr{};
			return parent ? parent->Id() : ResourceId{};
		};
		const auto dropZone =
		    DrawHierarchyRowDropFeedback(rowRect, documentId, false, parentOf, false, {}, inputAction);
		if (dropZone == HierarchyDropZone::Into && hasContent && hoveringIndentedContent && ImGui::GetDragDropPayload())
		{
			if (dragHoverTarget != id || mousePosition.x != dragHoverPosition.x ||
			    mousePosition.y != dragHoverPosition.y)
			{
				dragHoverTarget = id;
				dragHoverStartedAt = ImGui::GetTime();
				dragHoverPosition = mousePosition;
			}
		}
		else if (dragHoverTarget == id)
		{
			dragHoverTarget = {};
		}
		if (selection && pendingSelectionClick.Matches(entry) && ImGui::IsItemHovered())
		{
			pendingClickHovered = true;
		}
		if (open && hasContent)
		{
			for (const auto& child : children)
			{
				if (!filtering || searchMatches[child->Id().ToString()])
				{
					draw(child);
				}
			}
			ImGui::TreePop();
		}
		ImGui::PopID();
		if (recursivelyToggleDescendants)
		{
			SetHierarchyDescendantsOpen(object, "##gameObject", open,
			                            [](const GameObject::Ptr& child) { return child->Id().ToString(); });
		}
	};
	draw(asset.Root());
	if (managedInput ? inputCommand == 2
	                 : hierarchyCommandFocused && ImGui::GetIO().KeyShift && ImGui::IsKeyPressed(ImGuiKey_D, false))
	{
		selection->SelectEntries({});
		SetLegacySelected(selection, selected);
	}
	else if (managedInput ? inputCommand == 3
	                      : hierarchyCommandFocused && (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper) &&
	                            !ImGui::GetIO().KeyShift && ImGui::IsKeyPressed(ImGuiKey_I, false) &&
	                            !selection->entries.empty())
	{
		InvertSelection(asset, *selection, documentId);
		SetLegacySelected(selection, selected);
	}
	else if (managedInput ? inputCommand == 4
	                      : hierarchyCommandFocused && ImGui::GetIO().KeyShift &&
	                            ImGui::IsKeyPressed(ImGuiKey_C, false) && !selection->entries.empty())
	{
		SelectChildren(asset, *selection, documentId);
		SetLegacySelected(selection, selected);
	}
	ImGui::PopStyleVar();
	if (!pointerOverHierarchyRow)
	{
		Icons::DrawPanelContextMenu("PrefabHierarchyPanelActions", open);
	}
	ImGui::End();
	if (selection && pendingSelectionClick.active)
	{
		pendingSelectionClick.ObserveDrag(ImGui::IsMouseDragging(ImGuiMouseButton_Left, 5.0f));
		if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
		{
			pendingSelectionClick.Finish(*selection, pendingClickHovered);
			SetLegacySelected(selection, selected);
		}
		else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
		{
			pendingSelectionClick.Cancel();
		}
	}
	if (selection)
	{
		auto reconciled = selection->entries;
		Vector<ResourceId> objectIds;
		std::function<void(const GameObject::Ptr&)> collect = [&](const GameObject::Ptr& object)
		{
			if (!object)
			{
				return;
			}
			objectIds.push_back(object->Id());
			for (const auto& child : object->Children())
			{
				collect(child);
			}
		};
		collect(asset.Root());
		for (auto& entry : reconciled)
		{
			if (entry.kind == EditorSelectionKind::GameObject && entry.documentId == documentId && !entry.playSession)
			{
				entry.missing = std::find(objectIds.begin(), objectIds.end(), entry.objectId) == objectIds.end();
			}
		}
		selection->ReconcileEntries(std::move(reconciled));
		SetLegacySelected(selection, selected);
	}
	if (selected && !SelectedGameObject(asset))
	{
		ClearSelection();
	}
	return Result<bool>::Success(false);
}

void EditorHierarchy::RefreshSceneSearchMatches(const Scene& scene, ResourceId documentId)
{
	const String currentSearch(searchText.data());
	if (currentSearch == directSearchQuery && documentId == directSearchDocument)
	{
		return;
	}
	const bool typeOnly =
	    currentSearch.size() > 2 && (currentSearch.compare(0, 2, "t:") == 0 || currentSearch.compare(0, 2, "T:") == 0);
	const String filterText = typeOnly ? currentSearch.substr(2)
	                                   : (currentSearch == "t:" || currentSearch == "T:" ? String{} : currentSearch);
	directSearchMatches.clear();
	directSearchQuery = currentSearch;
	directSearchDocument = documentId;
	if (filterText.empty())
	{
		return;
	}
	const ImGuiTextFilter filter(filterText.c_str());
	Map<String, bool> searchMatches;
	for (const auto& root : scene.RootGameObjects())
	{
		BuildSceneSearchMatches(scene, root, filter, typeOnly, searchMatches, directSearchMatches);
	}
}

void EditorHierarchy::DrawEmpty(bool* open)
{
	if (open && !*open)
	{
		return;
	}
	if (ImGui::Begin("Hierarchy", open))
	{
		Icons::DrawPanelContextMenu("EmptyHierarchyPanelActions", open);
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
		ImGui::TextWrapped("Open a scene or Prefab from Project.");
		ImGui::PopStyleColor();
	}
	ImGui::End();
}

Result<bool> EditorHierarchy::DrawGameObject(Scene& scene, GameObject::Ptr node,
                                             const Vector<EditorSelectionEntry>& visibleRows,
                                             EditorSelectionContext* selection, ResourceId documentId, bool playSession,
                                             UInt64 documentRevision, bool editableScene,
                                             const Map<String, bool>& searchMatches, bool filtering,
                                             bool expandFilteredBranches)
{
	auto id = scene.PersistentId(node);
	if (filtering && id)
	{
		const auto match = searchMatches.find(id.value.ToString());
		if (match == searchMatches.end() || !match->second)
		{
			return Result<bool>::Success(false);
		}
	}
	auto name = scene.GameObjectName(node);
	auto enabled = scene.ActiveSelf(node);
	auto children = scene.ChildrenOf(node);
	if (!id || !name || !enabled || !children)
	{
		return Result<bool>::Failure("Cannot inspect hierarchy node");
	}
	const auto key = id.value.ToString();
	ImGui::PushID(key.c_str());
	String display = name.value.empty() ? String("Node ") + key.substr(0, 8) : name.value;
	const bool isDefaultParent = DefaultParent(scene, documentId) == id.value;
	if (isDefaultParent)
	{
		display += "  [Default Parent]";
	}
	const bool hasChildren = !children.value.empty();
	const Vector<GameObject::Ptr> orderedChildren = OrderedGameObjects(children.value, hierarchyAlphabeticalSort);
	const bool hasVisibleChildren =
	    filtering ? std::any_of(orderedChildren.begin(), orderedChildren.end(),
	                            [&](const auto& child)
	                            {
		                            const auto childId = scene.PersistentId(child);
		                            const auto match =
		                                childId ? searchMatches.find(childId.value.ToString()) : searchMatches.end();
		                            return match != searchMatches.end() && match->second;
	                            })
	              : hasChildren;
	ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_OpenOnArrow |
	                           ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_AllowOverlap;
	if (!hasVisibleChildren)
	{
		flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
	}
	const auto entry = GameObjectSelection(documentId, id.value, playSession);
	const bool selectedBeforeClick = selection ? selection->Contains(entry) : selected == id.value;
	if (selectedBeforeClick)
	{
		flags |= ImGuiTreeNodeFlags_Selected;
	}
	const auto active = scene.ActiveInHierarchy(node);
	const ImVec2 mousePosition = ImGui::GetIO().MousePos;
	const ImVec2 rowStart = ImGui::GetCursorScreenPos();
	const bool hoveringIndentedContent = mousePosition.x >= rowStart.x + ImGui::GetTreeNodeToLabelSpacing();
	const bool nodeOpen = IsHierarchyNodeOpen(key, "##node");
	const bool autoExpand = hasChildren && dragHoverTarget == id.value && hoveringIndentedContent &&
	                        mousePosition.x == dragHoverPosition.x && mousePosition.y == dragHoverPosition.y &&
	                        ImGui::GetTime() - dragHoverStartedAt > 0.7;
	if (autoExpand && !nodeOpen)
	{
		RecordDragAutoExpandedNode(key, "##node");
	}
	if (autoExpand || (filtering && expandFilteredBranches && hasVisibleChildren))
	{
		ImGui::SetNextItemOpen(true, ImGuiCond_Always);
	}
	if (active && !active.value)
	{
		ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.45f);
	}
	if (isDefaultParent)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(125, 195, 255, 255));
	}
	const Float32 rowHeight = std::max(18.f, ImGui::GetTextLineHeight());
	const bool open =
	    Icons::TreeNode("##node", flags, Icons::ForObject(node, prefabObjects.find(key) != prefabObjects.end()),
	                    renameTarget == id.value ? "" : display.c_str(), rowHeight, rowHeight * 2.f + 3.f);
	hierarchyRowIds.push_back(ImGui::GetItemID());
	if (isDefaultParent)
	{
		ImGui::PopStyleColor();
	}
	const bool recursivelyToggleDescendants = ImGui::IsItemToggledOpen() && ImGui::GetIO().KeyAlt;
	const ImRect rowRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
	const Float32 nameMin = rowStart.x + Icons::TreeNodeLabelOffset();
	const Float32 nameMax = SceneRowControlRect(rowRect, 0).Min.x - 3.f;
	const bool overName = mousePosition.x >= nameMin && mousePosition.x < nameMax;
	const bool renaming = renameTarget == id.value;
	if (keyboardFocusTarget == id.value)
	{
		ImGui::SetScrollHereY(0.5f);
		keyboardFocusTarget = {};
	}
	pointerOverHierarchyRow |= ImGui::IsMouseHoveringRect(rowRect.Min, rowRect.Max, false);
	const bool rowClicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
	const bool rowRightClicked = ImGui::IsItemClicked(ImGuiMouseButton_Right);
	const bool rowHovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlappedByItem |
	                                             ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
	const bool rowLabelDoubleClicked = rowHovered && overName && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
	bool inlineRenameChanged = false;
	if (active && !active.value)
	{
		ImGui::PopStyleVar();
	}
	if (renaming && nameMax - nameMin >= ImGui::GetFontSize())
	{
		const Float32 renameX = nameMin;
		const Float32 renameY = rowRect.Min.y;
		const ImGuiWindowTempData rowLayout = ImGui::GetCurrentWindow()->DC;
		ImGui::SetCursorScreenPos({renameX, renameY});
		ImGui::SetNextItemWidth(nameMax - renameX);
		const ImVec2 framePadding = ImGui::GetStyle().FramePadding;
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
		                    {framePadding.x, std::max(0.f, (rowRect.GetHeight() - ImGui::GetTextLineHeight()) * 0.5f)});
		if (renameFocusPending)
		{
			ImGui::SetKeyboardFocusHere();
			renameFocusPending = false;
		}
		const bool submit = ImGui::InputText("##HierarchyRename", renameBuffer.data(), renameBuffer.size(),
		                                     ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
		ImGui::PopStyleVar();
		const bool cancel = ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
		const bool finish = submit || ImGui::IsItemDeactivated();
		ImGui::GetCurrentWindow()->DC = rowLayout;
		if (cancel)
		{
			renameTarget = {};
			renameFocusPending = false;
		}
		else if (finish)
		{
			if (renameBuffer[0] != '\0')
			{
				auto renamed = scene.SetGameObjectName(node, renameBuffer.data());
				inlineRenameChanged = static_cast<bool>(renamed);
			}
			renameTarget = {};
			renameFocusPending = false;
		}
	}
	const bool visibleInScene = SceneObjectVisible(id.value);
	const bool pickableInScene = SceneObjectPickable(id.value);
	const bool showSceneControls =
	    rowRect.GetWidth() > rowHeight * 2.f && (rowHovered || !visibleInScene || !pickableInScene);
	bool sceneControlHovered = false;
	if (showSceneControls)
	{
		const ImRect visibilityRect = SceneRowControlRect(rowRect, 0);
		const ImRect pickabilityRect = SceneRowControlRect(rowRect, 1);
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		sceneControlHovered = visibilityRect.Contains(mouse) || pickabilityRect.Contains(mouse);
	}
	if (rowClicked && !sceneControlHovered && !(renaming && overName))
	{
		const ImGuiIO& clickInput = ImGui::GetIO();
		const bool labelClicked = overName;
		bool control = clickInput.KeyCtrl || clickInput.KeySuper;
		bool shift = clickInput.KeyShift;
		bool singleUnmodifiedClick =
		    !control && !shift && !clickInput.KeyAlt && !ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
		if (inputAction)
		{
			UInt32 clickState = (1u << 29) | (labelClicked ? 1u << 28 : 0) |
			                    (editableScene && !playSession ? 1u << 27 : 0) |
			                    (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) ? 1u << 26 : 0);
			auto click = inputAction(clickState);
			if (click && (click.value & (1u << 18)) != 0)
			{
				control = (click.value & 1u) != 0;
				shift = (click.value & 2u) != 0;
				singleUnmodifiedClick = (click.value & 4u) != 0;
			}
		}
		if (renameClickCandidate)
		{
			renameClickCandidate = {};
			renameClickReleasedAt = -1.0;
		}
		if (selectedBeforeClick && labelClicked && singleUnmodifiedClick && editableScene && !playSession &&
		    (!selection || selection->entries.size() == 1))
		{
			renameClickCandidate = id.value;
			renameClickReleasedAt = -1.0;
			renameClickDragged = false;
		}
		if (selection)
		{
			pendingSelectionClick.Begin(entry, visibleRows, control, shift, selection->revision);
		}
		else
		{
			selected = id.value;
		}
	}
	if (renameClickCandidate == id.value)
	{
		renameClickDragged |= ImGui::IsMouseDragging(ImGuiMouseButton_Left, 5.0f);
		if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
		{
			if (rowHovered && !renameClickDragged)
			{
				renameClickReleasedAt = ImGui::GetTime();
			}
			else
			{
				renameClickCandidate = {};
				renameClickReleasedAt = -1.0;
			}
		}
	}
	if (rowLabelDoubleClicked && !sceneControlHovered)
	{
		renameClickCandidate = {};
		renameClickReleasedAt = -1.0;
		RequestFocusSelection();
	}
	if (!sceneControlHovered && !renaming && ImGui::BeginDragDropSource())
	{
		const auto drag =
		    selection ? BeginHierarchyDragSession(*selection, entry, visibleRows) : BeginEditorDragSession({entry}, 0);
		if (drag)
		{
			ImGui::SetDragDropPayload(editorDragSessionPayloadType, &drag.value, sizeof(drag.value));
		}
		ImGui::TextUnformatted(display.c_str());
		ImGui::EndDragDropSource();
	}
	if (showSceneControls)
	{
		const ImRect visibilityRect = SceneRowControlRect(rowRect, 0);
		const ImRect pickabilityRect = SceneRowControlRect(rowRect, 1);
		if (DrawSceneRowControl("SceneVisibility", visibilityRect, true, visibleInScene, "Toggle Scene visibility"))
		{
			ToggleSceneObjectVisibility(scene, node, ImGui::GetIO().KeyAlt);
		}
		if (DrawSceneRowControl("ScenePickability", pickabilityRect, false, pickableInScene,
		                        "Toggle Scene pickability"))
		{
			ToggleSceneObjectPickability(scene, node, ImGui::GetIO().KeyAlt);
		}
	}
	auto parentOf = [&](ResourceId objectId)
	{
		auto objectResult = scene.GameObjectById(objectId);
		if (!objectResult)
		{
			return ResourceId{};
		}
		auto parent = objectResult.value->Parent();
		if (!parent)
		{
			return ResourceId{};
		}
		auto parentId = scene.PersistentId(parent);
		return parentId ? parentId.value : ResourceId{};
	};
	bool changed = inlineRenameChanged;
	const auto targetPrefabInstance = prefabInstanceByObject.find(key);
	const bool allowHierarchyDrop =
	    !playSession && (editableScene || targetPrefabInstance != prefabInstanceByObject.end());
	const ImRect dropRect(rowRect.Min, {std::max(rowRect.Min.x, nameMax), rowRect.Max.y});
	const auto dropZone = DrawHierarchyRowDropFeedback(
	    dropRect, documentId, playSession, parentOf, allowHierarchyDrop && !renaming && dropRect.GetWidth() > 0.f,
	    [this, &scene, &visibleRows, &parentOf, rowStart, documentId, targetId = id.value, &changed, editableScene,
	     targetInstance = targetPrefabInstance == prefabInstanceByObject.end()
	                          ? String{}
	                          : targetPrefabInstance->second](const EditorDragSession& drag, HierarchyDropZone zone)
	    {
		    const auto [dropTargetId, dropZone] = ResolveHierarchyDropAtCursor(
		        visibleRows, documentId, false, parentOf, drag, targetId, zone, ImGui::GetIO().MousePos.x,
		        rowStart.x + ImGui::GetTreeNodeToLabelSpacing(), ImGui::GetStyle().IndentSpacing);
		    if (!editableScene)
		    {
			    if (targetInstance.empty() ||
			        std::any_of(drag.sources.begin(), drag.sources.end(),
			                    [&](const EditorDragSource& source)
			                    {
				                    const auto owner = prefabInstanceByObject.find(source.identity.objectId.ToString());
				                    return owner == prefabInstanceByObject.end() || owner->second != targetInstance;
			                    }))
			    {
				    commandDiagnostic = "Prefab hierarchy moves must stay within one Prefab instance";
				    return;
			    }
		    }
		    const bool containsAsset =
		        std::any_of(drag.sources.begin(), drag.sources.end(), [](const EditorDragSource& source)
		                    { return source.identity.kind == EditorSelectionKind::Asset; });
		    auto result = containsAsset && assetDropAction
		                      ? assetDropAction(scene, drag, dropTargetId, dropZone, documentId)
		                      : ApplyHierarchyDrop(scene, drag, dropTargetId, dropZone, documentId);
		    if (result)
		    {
			    MarkDragDropSucceeded();
		    }
		    changed |= static_cast<bool>(result);
		    commandDiagnostic = result ? String{} : result.error;
	    },
	    inputAction, !hierarchyAlphabeticalSort && !filtering);
	if (dropZone == HierarchyDropZone::Into && hasChildren && hoveringIndentedContent && ImGui::GetDragDropPayload())
	{
		if (dragHoverTarget != id.value || mousePosition.x != dragHoverPosition.x ||
		    mousePosition.y != dragHoverPosition.y)
		{
			dragHoverTarget = id.value;
			dragHoverStartedAt = ImGui::GetTime();
			dragHoverPosition = mousePosition;
		}
	}
	else if (dragHoverTarget == id.value)
	{
		dragHoverTarget = {};
	}
	if (rowRightClicked && !sceneControlHovered)
	{
		bool contextSelectionAccepted = true;
		if (selection && !selection->Contains(entry))
		{
			contextSelectionAccepted = selection->SelectEntries({entry}, 0, entry);
			if (contextSelectionAccepted)
			{
				SetLegacySelected(selection, selected);
			}
		}
		if (contextSelectionAccepted && selection)
		{
			contextMenuTarget = EditorCommandContext::Capture(*selection, documentId, documentRevision);
			ImGui::OpenPopup("GameObjectActions");
		}
		else if (!selection)
		{
			ImGui::OpenPopup("GameObjectActions");
		}
	}
	if (ImGui::BeginPopup("GameObjectActions"))
	{
		EditorCommands commands;
		commands.Register({"hierarchy.create-empty-child",
		                   "Create Empty",
		                   {},
		                   [documentId, editableScene](const EditorCommandContext& context)
		                   {
			                   const auto* primary = context.selection.PrimaryEntry();
			                   return editableScene && primary && primary->kind == EditorSelectionKind::GameObject &&
			                                  primary->documentId == documentId && !primary->playSession &&
			                                  !primary->IsMissing()
			                              ? Result<void>{}
			                              : Result<void>::Failure("Select a valid object in this editable scene");
		                   },
		                   [&scene, selection, documentId, this](const EditorCommandContext& context)
		                   {
			                   const auto* primary = context.selection.PrimaryEntry();
			                   if (!primary)
			                   {
				                   return Result<void>::Failure("The hierarchy selection is empty");
			                   }
			                   auto parent = scene.GameObjectById(primary->objectId);
			                   if (!parent)
			                   {
				                   return Result<void>::Failure("The selected hierarchy object no longer exists");
			                   }
			                   auto created = scene.CreateGameObject("GameObject", parent.value);
			                   if (!created)
			                   {
				                   return Result<void>::Failure(created.error);
			                   }
			                   auto identity = scene.PersistentId(created.value);
			                   if (!identity)
			                   {
				                   scene.DestroyGameObject(created.value);
				                   return Result<void>::Failure(identity.error);
			                   }
			                   if (selection)
			                   {
				                   selection->SelectGameObject(documentId, identity.value);
				                   SetLegacySelected(selection, selected);
			                   }
			                   else
			                   {
				                   selected = identity.value;
			                   }
			                   if (renameNewObjects)
			                   {
				                   renameTarget = identity.value;
				                   std::fill(renameBuffer.begin(), renameBuffer.end(), '\0');
				                   std::copy_n("GameObject", 10, renameBuffer.data());
				                   renameFocusPending = true;
			                   }
			                   return Result<void>{};
		                   }});
		commands.Register(
		    {"hierarchy.duplicate", "Duplicate", "Ctrl+D",
		     [editableScene, documentId, duplicateObjects = duplicateObjectsAction](const EditorCommandContext& context)
		     {
			     const bool valid = std::all_of(context.selection.entries.begin(), context.selection.entries.end(),
			                                    [&](const EditorSelectionEntry& item)
			                                    {
				                                    return item.kind == EditorSelectionKind::GameObject &&
				                                           item.documentId == documentId && !item.playSession &&
				                                           !item.IsMissing();
			                                    });
			     return editableScene && duplicateObjects && valid && !context.selection.entries.empty()
			                ? Result<void>{}
			                : Result<void>::Failure("Select editable GameObjects to duplicate");
		     },
		     [&scene, duplicateObjects = duplicateObjectsAction](const EditorCommandContext& context)
		     {
			     Vector<ResourceId> ids;
			     ids.reserve(context.selection.entries.size());
			     for (const auto& item : context.selection.entries)
			     {
				     ids.push_back(item.objectId);
			     }
			     const auto* primary = context.selection.PrimaryEntry();
			     return duplicateObjects(scene, ids, primary ? primary->objectId : ResourceId{});
		     }});
		commands.Register({"hierarchy.rename", "Rename", HierarchyRenameShortcutLabel(),
		                   [editableScene, documentId, targetId = entry.objectId](const EditorCommandContext& context)
		                   {
			                   const auto* primary = context.selection.PrimaryEntry();
			                   return editableScene && context.selection.entries.size() == 1 && primary &&
			                                  primary->kind == EditorSelectionKind::GameObject &&
			                                  primary->documentId == documentId && primary->objectId == targetId &&
			                                  !primary->playSession && !primary->IsMissing()
			                              ? Result<void>{}
			                              : Result<void>::Failure("Rename requires one editable GameObject");
		                   },
		                   [this, &scene, targetId = entry.objectId](const EditorCommandContext&)
		                   {
			                   auto object = scene.GameObjectById(targetId);
			                   if (!object)
			                   {
				                   return Result<void>::Failure(object.error);
			                   }
			                   auto name = object.value->Name();
			                   if (!name)
			                   {
				                   return Result<void>::Failure(name.error);
			                   }
			                   renameTarget = targetId;
			                   std::fill(renameBuffer.begin(), renameBuffer.end(), '\0');
			                   std::copy_n(name.value.data(), std::min(name.value.size(), renameBuffer.size() - 1),
			                               renameBuffer.data());
			                   renameFocusPending = true;
			                   return Result<void>{};
		                   }});
		commands.Register(
		    {"hierarchy.delete", "Delete", "Delete",
		     [documentId, playSession, deleteObjects = deleteObjectsAction](const EditorCommandContext& context)
		     {
			     const bool valid = std::all_of(context.selection.entries.begin(), context.selection.entries.end(),
			                                    [&](const EditorSelectionEntry& item)
			                                    {
				                                    return item.kind == EditorSelectionKind::GameObject &&
				                                           item.documentId == documentId &&
				                                           item.playSession == playSession && !item.IsMissing();
			                                    });
			     return !playSession && deleteObjects && valid && !context.selection.entries.empty()
			                ? Result<void>{}
			                : Result<void>::Failure("Select editable GameObjects to delete");
		     },
		     [this](const EditorCommandContext& context)
		     {
			     pendingDeleteIds.clear();
			     pendingDeleteIds.reserve(context.selection.entries.size());
			     for (const auto& item : context.selection.entries)
			     {
				     pendingDeleteIds.push_back(item.objectId);
			     }
			     const auto* primary = context.selection.PrimaryEntry();
			     pendingDeletePrimary = primary ? primary->objectId : ResourceId{};
			     return Result<void>{};
		     }});
		commands.Register({"hierarchy.select-children",
		                   "Select Children",
		                   {},
		                   [editableScene, documentId, playSession, &scene](const EditorCommandContext& context)
		                   {
			                   if (!editableScene || context.selection.entries.empty())
			                   {
				                   return Result<void>::Failure("Select editable GameObjects with descendants");
			                   }
			                   bool hasDescendants = false;
			                   std::function<void(const GameObject::Ptr&)> findDescendants =
			                       [&](const GameObject::Ptr& object)
			                   {
				                   for (const auto& child : object->Children())
				                   {
					                   hasDescendants = true;
					                   findDescendants(child);
				                   }
			                   };
			                   for (const auto& item : context.selection.entries)
			                   {
				                   if (item.kind != EditorSelectionKind::GameObject || item.documentId != documentId ||
				                       item.playSession != playSession || item.IsMissing())
				                   {
					                   return Result<void>::Failure("Select GameObjects in the active Hierarchy first");
				                   }
				                   auto object = scene.GameObjectById(item.objectId);
				                   if (!object)
				                   {
					                   return Result<void>::Failure(object.error);
				                   }
				                   findDescendants(object.value);
			                   }
			                   return hasDescendants ? Result<void>{}
			                                         : Result<void>::Failure("The selection has no child GameObjects");
		                   },
		                   [this, &scene, selection, documentId, playSession](const EditorCommandContext&)
		                   {
			                   if (!selection)
			                   {
				                   return Result<void>::Failure("Hierarchy selection is unavailable");
			                   }
			                   auto selectedChildren = SelectChildren(scene, *selection, documentId, playSession);
			                   if (selectedChildren)
			                   {
				                   SetLegacySelected(selection, selected);
			                   }
			                   return selectedChildren;
		                   }});
		commands.Register(
		    {"hierarchy.select-prefab-root", "Prefab/Select Root", "Ctrl+Shift+R",
		     [this, &scene, documentId](const EditorCommandContext& context)
		     {
			     return OutermostPrefabRoots(scene, context.selection.entries, prefabObjects, documentId).empty()
			                ? Result<void>::Failure("Select an object inside a Prefab instance")
			                : Result<void>{};
		     },
		     [this, &scene, selection, documentId](const EditorCommandContext& context)
		     {
			     if (!selection)
			     {
				     return Result<void>::Failure("Hierarchy selection is unavailable");
			     }
			     auto roots = OutermostPrefabRoots(scene, context.selection.entries, prefabObjects, documentId);
			     if (roots.empty())
			     {
				     return Result<void>::Failure("The selection has no Prefab instance roots");
			     }
			     if (!selection->SelectEntries(std::move(roots)))
			     {
				     return Result<void>::Failure("The current selection cannot be changed yet");
			     }
			     SetLegacySelected(selection, selected);
			     return Result<void>{};
		     }});
		const EditorCommandContext current =
		    selection ? EditorCommandContext::Capture(*selection, documentId, documentRevision)
		              : EditorCommandContext{};
		const auto menuCanExecute = [&](const char* command)
		{ return contextMenuTarget && static_cast<bool>(commands.CanExecute(command, *contextMenuTarget, current)); };
		UInt32 menuCapabilities = 0;
		const auto addCapability = [&](UInt32 command, bool enabled)
		{
			if (enabled)
			{
				menuCapabilities |= 1u << (command - 1);
			}
		};
		addCapability(1, menuCanExecute("hierarchy.create-empty-child"));
		addCapability(2, canCopySelection && static_cast<bool>(copySelectionAction));
		addCapability(3, canCopySelection && static_cast<bool>(cutSelectionAction));
		addCapability(4, canPasteAsChild && static_cast<bool>(pasteAsChildAction));
		addCapability(5, selection && !visibleRows.empty());
		addCapability(6, selection && !selection->entries.empty());
		addCapability(7, selection && !selection->entries.empty());
		if (editableScene && contextMenuTarget)
		{
			addCapability(DefaultParent(scene, documentId) == entry.objectId ? 8 : 9, true);
		}
		addCapability(10, menuCanExecute("hierarchy.duplicate"));
		addCapability(11, menuCanExecute("hierarchy.select-children"));
		addCapability(12, menuCanExecute("hierarchy.select-prefab-root"));
		addCapability(13, menuCanExecute("hierarchy.create-empty-parent"));
		addCapability(14, menuCanExecute("hierarchy.rename"));
		addCapability(15, menuCanExecute("hierarchy.delete"));
		bool managedMenu = false;
		UInt32 managedCommand = 0;
		if (contextMenuDrawer)
		{
			auto drawn = contextMenuDrawer(menuCapabilities);
			if (drawn && drawn.value <= 15)
			{
				managedMenu = true;
				managedCommand = drawn.value;
			}
		}
		const auto menuItem = [&](UInt32 command, const char* label, const char* shortcut, bool enabled)
		{ return managedMenu ? managedCommand == command : Icons::MenuItem(label, shortcut, false, enabled); };
		const auto canCreate = contextMenuTarget
		                           ? commands.CanExecute("hierarchy.create-empty-child", *contextMenuTarget, current)
		                           : Result<void>::Failure("The hierarchy menu target is unavailable");
		if (menuItem(1, "Create Empty", nullptr, static_cast<bool>(canCreate)))
		{
			auto executed = commands.Execute("hierarchy.create-empty-child", *contextMenuTarget, current);
			changed = static_cast<bool>(executed);
		}
		if (menuItem(2, "Copy", "Ctrl+C", canCopySelection && static_cast<bool>(copySelectionAction)))
		{
			auto copied = copySelectionAction();
			commandDiagnostic = copied ? String{} : copied.error;
		}
		if (menuItem(3, "Cut", "Ctrl+X", canCopySelection && static_cast<bool>(cutSelectionAction)))
		{
			auto cut = cutSelectionAction();
			commandDiagnostic = cut ? String{} : cut.error;
			changed |= static_cast<bool>(cut);
		}
		if (menuItem(4, "Paste as Child", "Ctrl+Shift+V", canPasteAsChild && static_cast<bool>(pasteAsChildAction)))
		{
			auto pasted = pasteAsChildAction();
			commandDiagnostic = pasted ? String{} : pasted.error;
			changed |= static_cast<bool>(pasted);
		}
		if (menuItem(5, "Select All", nullptr, selection && !visibleRows.empty()))
		{
			if (selection->SelectEntries(visibleRows))
			{
				SetLegacySelected(selection, selected);
			}
		}
		if (menuItem(6, "Deselect All", nullptr, selection && !selection->entries.empty()))
		{
			if (selection->SelectEntries({}))
			{
				SetLegacySelected(selection, selected);
				ClearSelection();
			}
		}
		if (menuItem(7, "Invert Selection", nullptr, selection && !selection->entries.empty()))
		{
			Vector<EditorSelectionEntry> inverted;
			for (const auto& visibleRow : visibleRows)
			{
				if (!selection->Contains(visibleRow))
				{
					inverted.push_back(visibleRow);
				}
			}
			if (selection->SelectEntries(std::move(inverted)))
			{
				SetLegacySelected(selection, selected);
			}
		}
		if (editableScene)
		{
			const ResourceId currentDefaultParent = DefaultParent(scene, documentId);
			if (currentDefaultParent == id.value)
			{
				if (menuItem(8, "Clear Default Parent", nullptr, true))
				{
					ClearDefaultParent();
				}
			}
			else if (menuItem(9, "Set as Default Parent", nullptr, true))
			{
				SetDefaultParent(documentId, id.value);
			}
		}
		const auto canDuplicate = contextMenuTarget
		                              ? commands.CanExecute("hierarchy.duplicate", *contextMenuTarget, current)
		                              : Result<void>::Failure("The hierarchy menu target is unavailable");
		if (menuItem(10, "Duplicate", "Ctrl+D", static_cast<bool>(canDuplicate)))
		{
			auto duplicated = commands.Execute("hierarchy.duplicate", *contextMenuTarget, current);
			changed = static_cast<bool>(duplicated);
		}
		const auto canSelectChildren =
		    contextMenuTarget ? commands.CanExecute("hierarchy.select-children", *contextMenuTarget, current)
		                      : Result<void>::Failure("The hierarchy menu target is unavailable");
		if (menuItem(11, "Select Children", nullptr, static_cast<bool>(canSelectChildren)))
		{
			auto selectedChildren = commands.Execute("hierarchy.select-children", *contextMenuTarget, current);
			commandDiagnostic = selectedChildren ? String{} : selectedChildren.error;
		}
		const auto canSelectPrefabRoot =
		    contextMenuTarget ? commands.CanExecute("hierarchy.select-prefab-root", *contextMenuTarget, current)
		                      : Result<void>::Failure("The hierarchy menu target is unavailable");
		const bool prefabMenuOpen =
		    managedMenu ? managedCommand == 12 : Icons::BeginMenu("Prefab", static_cast<bool>(canSelectPrefabRoot));
		if (prefabMenuOpen)
		{
			if (managedMenu || Icons::MenuItem("Select Root", "Ctrl+Shift+R"))
			{
				auto selectedRoot = commands.Execute("hierarchy.select-prefab-root", *contextMenuTarget, current);
				commandDiagnostic = selectedRoot ? String{} : selectedRoot.error;
			}
			if (!managedMenu)
			{
				ImGui::EndMenu();
			}
		}
		commands.Register({"hierarchy.create-empty-parent", "Create Empty Parent", "Ctrl+Shift+G",
		                   [editableScene, documentId](const EditorCommandContext& context)
		                   {
			                   return editableScene && !context.selection.entries.empty() &&
			                                  std::all_of(context.selection.entries.begin(),
			                                              context.selection.entries.end(),
			                                              [documentId](const EditorSelectionEntry& item)
			                                              {
				                                              return item.kind == EditorSelectionKind::GameObject &&
				                                                     item.documentId == documentId &&
				                                                     !item.playSession && !item.IsMissing();
			                                              })
			                              ? Result<void>{}
			                              : Result<void>::Failure("Select editable GameObjects to create a parent");
		                   },
		                   [&scene, selection, documentId, this](const EditorCommandContext& context)
		                   {
			                   auto created = CreateEmptyParent(scene, context.selection.entries, documentId);
			                   if (!created)
			                   {
				                   return Result<void>::Failure(created.error);
			                   }
			                   if (selection)
			                   {
				                   selection->SelectGameObject(documentId, created.value);
				                   SetLegacySelected(selection, selected);
			                   }
			                   else
			                   {
				                   selected = created.value;
			                   }
			                   if (renameNewObjects)
			                   {
				                   renameTarget = created.value;
				                   std::fill(renameBuffer.begin(), renameBuffer.end(), '\0');
				                   std::copy_n("GameObject", 10, renameBuffer.data());
				                   renameFocusPending = true;
			                   }
			                   return Result<void>{};
		                   }});
		const auto canCreateParent =
		    contextMenuTarget ? commands.CanExecute("hierarchy.create-empty-parent", *contextMenuTarget, current)
		                      : Result<void>::Failure("The hierarchy menu target is unavailable");
		if (menuItem(13, "Create Empty Parent", "Ctrl+Shift+G", static_cast<bool>(canCreateParent)))
		{
			auto created = commands.Execute("hierarchy.create-empty-parent", *contextMenuTarget, current);
			changed = static_cast<bool>(created);
		}
		const auto canRename = contextMenuTarget ? commands.CanExecute("hierarchy.rename", *contextMenuTarget, current)
		                                         : Result<void>::Failure("The hierarchy menu target is unavailable");
		if (menuItem(14, "Rename", HierarchyRenameShortcutLabel(), static_cast<bool>(canRename)))
		{
			commands.Execute("hierarchy.rename", *contextMenuTarget, current);
		}
		const auto canDelete = contextMenuTarget ? commands.CanExecute("hierarchy.delete", *contextMenuTarget, current)
		                                         : Result<void>::Failure("The hierarchy menu target is unavailable");
		if (menuItem(15, "Delete", "Delete", static_cast<bool>(canDelete)))
		{
			commands.Execute("hierarchy.delete", *contextMenuTarget, current);
		}
		ImGui::EndPopup();
	}
	if (selection && pendingSelectionClick.Matches(entry) && rowHovered)
	{
		pendingClickHovered = true;
	}
	if (open && hasVisibleChildren)
	{
		for (GameObject::Ptr child : orderedChildren)
		{
			auto drawn = DrawGameObject(scene, child, visibleRows, selection, documentId, playSession, documentRevision,
			                            editableScene, searchMatches, filtering, expandFilteredBranches);
			if (!drawn)
			{
				ImGui::TreePop();
				ImGui::PopID();
				return drawn;
			}
			changed |= drawn.value;
		}
		ImGui::TreePop();
	}
	ImGui::PopID();
	if (recursivelyToggleDescendants)
	{
		SetHierarchyDescendantsOpen(node, "##node", open,
		                            [&scene](const GameObject::Ptr& child)
		                            {
			                            const auto childId = scene.PersistentId(child);
			                            return childId ? childId.value.ToString() : child->Id().ToString();
		                            });
	}
	return Result<bool>::Success(changed);
}

Result<bool> EditorHierarchy::Draw(Scene& scene, bool* open, const LinkedSceneResource* linked,
                                   EditorSelectionContext* selection, ResourceId documentId, bool playSession,
                                   UInt64 documentRevision, DuplicateObjectsAction duplicateObjects,
                                   DeleteObjectsAction deleteObjects, AssetDropAction assetDrop, String sceneName,
                                   VirtualFileSystem* userFiles, bool copySelectionAvailable,
                                   bool pasteAsChildAvailable, CopySelectionAction copyAction,
                                   CutSelectionAction cutAction, PasteAsChildAction pasteAction)
{
	if (open && !*open)
	{
		return Result<bool>::Success(false);
	}
	if (!hierarchySettingsLoaded && userFiles)
	{
		hierarchySettingsLoaded = true;
		auto path = VirtualPath::Parse("user:Settings/Hierarchy.json");
		if (path)
		{
			auto text = userFiles->ReadText(path.value);
			if (text)
			{
				try
				{
					const auto json = nlohmann::json::parse(ToStdString(text.value));
					if (json.value("version", 0) == 1)
					{
						renameNewObjects = json.value("renameNewObjects", true);
						hierarchyAlphabeticalSort = json.value("alphabeticalSort", false);
					}
				}
				catch (const std::exception&)
				{
					commandDiagnostic = "Cannot parse Hierarchy settings";
				}
			}
		}
	}
	duplicateObjectsAction = std::move(duplicateObjects);
	deleteObjectsAction = std::move(deleteObjects);
	assetDropAction = std::move(assetDrop);
	canCopySelection = copySelectionAvailable;
	canPasteAsChild = pasteAsChildAvailable;
	copySelectionAction = std::move(copyAction);
	cutSelectionAction = std::move(cutAction);
	pasteAsChildAction = std::move(pasteAction);
	pendingDeleteIds.clear();
	pendingDeletePrimary = {};
	prefabObjects.clear();
	prefabInstanceByObject.clear();
	if (linked)
	{
		for (const auto& scope : linked->scopedIds)
		{
			for (const auto& entry : scope.second)
			{
				prefabObjects.emplace(entry.second, true);
				prefabInstanceByObject.emplace(entry.second, scope.first);
			}
		}
	}
	ImGui::Begin("Hierarchy", open);
	ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, 14.f);
	UpdateDragExpansionTracking();
	const bool editableScene = linked == nullptr && !playSession;
	bool createRootRequested = false;
	bool createChildRequested = false;
	if (Icons::ToolbarButton("CreateRoot", Icons::Icon::Add, "Create", false, 0.f, nullptr, "+"))
	{
		ImGui::OpenPopup("HierarchyCreateRoot");
	}
	if (ImGui::BeginPopup("HierarchyCreateRoot"))
	{
		createRootRequested = Icons::MenuItem("Create Empty", "Ctrl+Shift+N", false, editableScene);
		const auto* primary = selection ? selection->PrimaryEntry() : nullptr;
		const bool canCreateChild = editableScene && primary && primary->kind == EditorSelectionKind::GameObject &&
		                            primary->documentId == documentId && primary->playSession == playSession &&
		                            !primary->IsMissing();
		createChildRequested = Icons::MenuItem("Create Empty Child", "Alt+Shift+N", false, canCreateChild);
		ImGui::EndPopup();
	}
	ImGui::SameLine();
	const bool searchFieldActive = DrawHierarchySearchField(
	    searchText, Icons::ToolbarButtonSize() + ImGui::GetStyle().ItemSpacing.x, ConsumeSearchFocusRequest());
	ImGui::SameLine();
	if (Icons::ToolbarButton("...", Icons::Icon::More, "Hierarchy options", false, 0.f, nullptr, "…"))
	{
		ImGui::OpenPopup("HierarchyOptions");
	}
	if (ImGui::BeginPopup("HierarchyOptions"))
	{
		bool settingsChanged = ImGui::Checkbox("Rename New Objects", &renameNewObjects);
		settingsChanged = ImGui::Checkbox("Alphabetical Sorting", &hierarchyAlphabeticalSort) || settingsChanged;
		if (settingsChanged && userFiles)
		{
			auto path = VirtualPath::Parse("user:Settings/Hierarchy.json");
			if (path)
			{
				const String text = ToUrsaString(nlohmann::json{
				    {"version", 1},
				    {"renameNewObjects", renameNewObjects},
				    {"alphabeticalSort",
				     hierarchyAlphabeticalSort}}.dump(2));
				Vector<UInt8> bytes(text.begin(), text.end());
				auto written = userFiles->WriteAtomic(path.value, bytes);
				commandDiagnostic = written ? String{} : written.error;
			}
		}
		ImGui::EndPopup();
	}
	AutoScrollHierarchyWhileDragging(ImGui::GetCursorScreenPos().y);
	const String currentSearch(searchText.data());
	const bool typeOnly =
	    currentSearch.size() > 2 && (currentSearch.compare(0, 2, "t:") == 0 || currentSearch.compare(0, 2, "T:") == 0);
	const String filterText = typeOnly ? currentSearch.substr(2)
	                                   : (currentSearch == "t:" || currentSearch == "T:" ? String{} : currentSearch);
	ImGuiTextFilter hierarchyFilter(filterText.c_str());
	const bool filtering = !filterText.empty();
	const bool expandFilteredBranches =
	    filtering && (currentSearch != previousSearchText || documentId != previousSearchDocument);
	previousSearchText = currentSearch;
	previousSearchDocument = documentId;
	Map<String, bool> searchMatches;
	Map<String, bool> directMatches;
	if (filtering)
	{
		for (const auto& root : scene.RootGameObjects())
		{
			BuildSceneSearchMatches(scene, root, hierarchyFilter, typeOnly, searchMatches, directMatches);
		}
	}
	directSearchMatches = std::move(directMatches);
	directSearchQuery = currentSearch;
	directSearchDocument = documentId;
	const String groupKey = documentId.ToString();
	if (sceneName.empty())
	{
		sceneName = "Scene";
	}
	const Size extension = sceneName.rfind('.');
	if (extension != String::npos)
	{
		sceneName.resize(extension);
	}
	if (filtering)
	{
		ImGui::SetNextItemOpen(true, ImGuiCond_Always);
	}
	ImGui::PushID(groupKey.c_str());
	const bool showSceneRoots = Icons::TreeNode(
	    "##sceneGroup",
	    ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick |
	        ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_NoTreePushOnOpen,
	    Icons::Icon::Scene, sceneName.c_str(), 18.f, 0.f);
	ImGui::PopID();
	if (!ImGui::GetDragDropPayload())
	{
		dragHoverTarget = {};
	}
	if (selection && selection->MissingCount())
	{
		ImGui::TextDisabled("%zu selected object(s) no longer exist", selection->MissingCount());
	}
	pendingClickHovered = false;
	pointerOverHierarchyRow = false;
	if (renameClickCandidate && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
	    ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows))
	{
		renameClickCandidate = {};
		renameClickReleasedAt = -1.0;
	}
	Vector<EditorSelectionEntry> visibleRows;
	if (showSceneRoots)
	{
		for (const auto& root : OrderedGameObjects(scene.RootGameObjects(), hierarchyAlphabeticalSort))
		{
			AppendVisibleRows(scene, root, documentId, visibleRows, "##node", playSession, searchMatches, filtering,
			                  expandFilteredBranches, hierarchyAlphabeticalSort);
		}
	}
	visibleSelectionRows = visibleRows;
	const ImGuiID focusedHierarchyItem = ImGui::GetFocusID();
	const bool hierarchyRowFocused =
	    focusedHierarchyItem != 0 &&
	    std::find(hierarchyRowIds.begin(), hierarchyRowIds.end(), focusedHierarchyItem) != hierarchyRowIds.end();
	hierarchyRowIds.clear();
	const bool hierarchyCommandFocused = selection && hierarchyRowFocused &&
	                                     ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
	                                     !ImGui::GetIO().WantTextInput;
	const bool hierarchyWindowFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
	const bool hierarchyKeyboardFocused = hierarchyRowFocused && hierarchyWindowFocused;
	UInt32 inputCapabilities = hierarchyKeyboardFocused ? (1u << 31) | 0x0ff0u : 0;
	if (searchFieldActive && hierarchyWindowFocused)
	{
		inputCapabilities |= (1u << 30) | 0xc000u;
	}
	if (hierarchyCommandFocused && !visibleRows.empty())
	{
		inputCapabilities |= 1u;
	}
	if (hierarchyCommandFocused && !selection->entries.empty())
	{
		inputCapabilities |= 2u | 4u | 8u;
	}
	if (hierarchyCommandFocused && !playSession && !selection->entries.empty())
	{
		inputCapabilities |= 0x3000u;
	}
	bool managedInput = false;
	UInt32 inputCommand = 0;
	UInt32 inputModifiers = 0;
	if (inputAction)
	{
		auto input = inputAction(inputCapabilities);
		if (input)
		{
			managedInput = true;
			const UInt32 action = input.value & 0xffffu;
			if (action > 0 && action <= 16 && (inputCapabilities & (1u << (action - 1))) != 0)
			{
				inputCommand = action;
				inputModifiers = input.value & 0x30000u;
			}
		}
	}
	if (selection &&
	    (managedInput
	         ? inputCommand == 1
	         : hierarchyCommandFocused && !visibleRows.empty() && (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper) &&
	               ImGui::IsKeyPressed(ImGuiKey_A, false)) &&
	    selection->SelectEntries(visibleRows))
	{
		SetLegacySelected(selection, selected);
	}
	bool changed = false;
	if (managedInput ? inputCommand == 2
	                 : hierarchyCommandFocused && ImGui::GetIO().KeyShift && ImGui::IsKeyPressed(ImGuiKey_D, false))
	{
		changed |= selection->SelectEntries({});
		SetLegacySelected(selection, selected);
	}
	else if (managedInput ? inputCommand == 3
	                      : hierarchyCommandFocused && (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper) &&
	                            !ImGui::GetIO().KeyShift && ImGui::IsKeyPressed(ImGuiKey_I, false) &&
	                            !selection->entries.empty())
	{
		auto inverted = InvertSelection(scene, *selection, documentId, playSession);
		changed |= static_cast<bool>(inverted);
		SetLegacySelected(selection, selected);
	}
	else if (managedInput ? inputCommand == 4
	                      : hierarchyCommandFocused && ImGui::GetIO().KeyShift &&
	                            ImGui::IsKeyPressed(ImGuiKey_C, false) && !selection->entries.empty())
	{
		auto children = SelectChildren(scene, *selection, documentId, playSession);
		changed |= static_cast<bool>(children);
		SetLegacySelected(selection, selected);
	}
	auto beginRename = [this](ResourceId id)
	{
		if (!renameNewObjects)
		{
			return;
		}
		renameTarget = id;
		std::fill(renameBuffer.begin(), renameBuffer.end(), '\0');
		std::copy_n("GameObject", 10, renameBuffer.data());
		renameFocusPending = true;
	};
	auto createEmptyRoot = [&]() -> Result<void>
	{
		if (!editableScene)
		{
			return Result<void>::Failure("The current hierarchy is read-only");
		}
		auto created = scene.CreateGameObject("GameObject");
		if (!created)
		{
			return Result<void>::Failure(created.error);
		}
		auto identity = scene.PersistentId(created.value);
		if (!identity)
		{
			scene.DestroyGameObject(created.value);
			return Result<void>::Failure(identity.error);
		}
		if (selection)
		{
			selection->SelectGameObject(documentId, identity.value);
			SetLegacySelected(selection, selected);
		}
		else
		{
			selected = identity.value;
		}
		beginRename(identity.value);
		searchText.fill(0);
		return {};
	};
	auto createEmptyChild = [&]() -> Result<void>
	{
		if (!editableScene || !selection)
		{
			return Result<void>::Failure("Create Empty Child requires an editable Scene selection");
		}
		const auto* primary = selection->PrimaryEntry();
		if (!primary || primary->kind != EditorSelectionKind::GameObject || primary->documentId != documentId ||
		    primary->playSession != playSession || primary->IsMissing())
		{
			return Result<void>::Failure("Select a GameObject to create an empty child");
		}
		auto parent = scene.GameObjectById(primary->objectId);
		if (!parent)
		{
			return Result<void>::Failure(parent.error);
		}
		auto created = scene.CreateGameObject("GameObject", parent.value);
		if (!created)
		{
			return Result<void>::Failure(created.error);
		}
		auto identity = scene.PersistentId(created.value);
		if (!identity)
		{
			scene.DestroyGameObject(created.value);
			return Result<void>::Failure(identity.error);
		}
		selection->SelectGameObject(documentId, identity.value);
		SetLegacySelected(selection, selected);
		beginRename(identity.value);
		searchText.fill(0);
		return {};
	};
	const ImGuiIO& hierarchyInput = ImGui::GetIO();
	const bool keyDown = managedInput ? inputCommand == 5 : ImGui::IsKeyPressed(ImGuiKey_DownArrow, false);
	const bool keyUp = managedInput ? inputCommand == 6 : ImGui::IsKeyPressed(ImGuiKey_UpArrow, false);
	const bool keyHome = managedInput ? inputCommand == 7 : ImGui::IsKeyPressed(ImGuiKey_Home, false);
	const bool keyEnd = managedInput ? inputCommand == 8 : ImGui::IsKeyPressed(ImGuiKey_End, false);
	const bool keyPageDown = managedInput ? inputCommand == 9 : ImGui::IsKeyPressed(ImGuiKey_PageDown, false);
	const bool keyPageUp = managedInput ? inputCommand == 10 : ImGui::IsKeyPressed(ImGuiKey_PageUp, false);
	const bool keyLeft = managedInput ? inputCommand == 11 : ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false);
	const bool keyRight = managedInput ? inputCommand == 12 : ImGui::IsKeyPressed(ImGuiKey_RightArrow, false);
	const bool searchNavigationKey =
	    managedInput ? inputCommand == 15 || inputCommand == 16 : searchFieldActive && (keyUp || keyDown);
	const bool keyboardNavigation = managedInput ? (inputCommand >= 5 && inputCommand <= 14) || searchNavigationKey
	                                             : ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
	                                                   (!hierarchyInput.WantTextInput || searchNavigationKey) &&
	                                                   (hierarchyRowFocused || searchNavigationKey);
	const bool inputShift = managedInput ? (inputModifiers & (1u << 16)) != 0 : hierarchyInput.KeyShift;
	const bool inputAlt = managedInput ? (inputModifiers & (1u << 17)) != 0 : hierarchyInput.KeyAlt;
	if (keyboardNavigation)
	{
		const bool toggleVisibility = managedInput
		                                  ? inputCommand == 13
		                                  : !searchNavigationKey && !hierarchyInput.KeyCtrl && !hierarchyInput.KeyAlt &&
		                                        !hierarchyInput.KeyShift && ImGui::IsKeyPressed(ImGuiKey_H, false);
		const bool togglePickability = managedInput ? inputCommand == 14
		                                            : !searchNavigationKey && !hierarchyInput.KeyCtrl &&
		                                                  !hierarchyInput.KeyAlt && !hierarchyInput.KeyShift &&
		                                                  ImGui::IsKeyPressed(ImGuiKey_L, false);
		if (searchNavigationKey)
		{
			EnsureHierarchySelectionVisible(visibleRows, selection, documentId, selected, keyboardFocusTarget);
		}
		else if ((toggleVisibility || togglePickability) && !playSession)
		{
			Vector<GameObject::Ptr> selectedObjects;
			bool validSelection = selection && !selection->entries.empty();
			if (validSelection)
			{
				for (const EditorSelectionEntry& entry : selection->entries)
				{
					if (entry.kind != EditorSelectionKind::GameObject || entry.documentId != documentId ||
					    entry.playSession || entry.IsMissing())
					{
						validSelection = false;
						break;
					}
					auto object = scene.GameObjectById(entry.objectId);
					if (!object)
					{
						validSelection = false;
						break;
					}
					selectedObjects.push_back(object.value);
				}
			}
			else if (!selection && selected)
			{
				auto object = scene.GameObjectById(selected);
				if (object)
				{
					selectedObjects.push_back(object.value);
					validSelection = true;
				}
			}
			if (validSelection && !selectedObjects.empty())
			{
				if (toggleVisibility)
				{
					ToggleSceneObjectsVisibility(scene, selectedObjects);
				}
				else
				{
					ToggleSceneObjectsPickability(scene, selectedObjects);
				}
				changed = true;
			}
		}
		else if (keyDown)
		{
			NavigateHierarchySelection(visibleRows, selection, selected, 1, inputShift, keyboardFocusTarget);
		}
		else if (keyUp)
		{
			NavigateHierarchySelection(visibleRows, selection, selected, -1, inputShift, keyboardFocusTarget);
		}
		else if (keyHome || keyEnd)
		{
			NavigateHierarchySelectionToEdge(visibleRows, selection, selected, keyEnd, inputShift, keyboardFocusTarget);
		}
		else if (keyPageDown || keyPageUp)
		{
			const Int32 pageStep = static_cast<Int32>(
			    std::max(1.f, std::floor(ImGui::GetContentRegionAvail().y / ImGui::GetFrameHeight())));
			const Int32 offset = keyPageDown ? pageStep : -pageStep;
			NavigateHierarchySelectionByOffset(visibleRows, selection, selected, offset, inputShift,
			                                   keyboardFocusTarget);
		}
		else if (keyLeft || keyRight)
		{
			const bool expand = keyRight;
			const auto* primary = selection ? selection->PrimaryEntry() : nullptr;
			const ResourceId activeId = primary && primary->kind == EditorSelectionKind::GameObject &&
			                                    primary->documentId == documentId && primary->playSession == playSession
			                                ? primary->objectId
			                                : selected;
			auto setSceneDescendantsOpen = [&scene](const GameObject::Ptr& object, bool open)
			{
				auto keyForObject = [&scene](const GameObject::Ptr& child)
				{
					auto childId = scene.PersistentId(child);
					return childId ? childId.value.ToString() : String{};
				};
				SetHierarchyDescendantsOpen(object, "##node", open, keyForObject);
			};
			if (selection && selection->entries.size() > 1)
			{
				for (const EditorSelectionEntry& entry : selection->entries)
				{
					if (entry.kind != EditorSelectionKind::GameObject || entry.documentId != documentId ||
					    entry.playSession != playSession || entry.IsMissing())
					{
						continue;
					}
					auto selectedObject = scene.GameObjectById(entry.objectId);
					auto selectedChildren = selectedObject
					                            ? scene.ChildrenOf(selectedObject.value)
					                            : Result<Vector<GameObject::Ptr>>::Failure("Missing GameObject");
					if (selectedObject && selectedChildren && !selectedChildren.value.empty() && !filtering)
					{
						auto selectedId = scene.PersistentId(selectedObject.value);
						if (selectedId)
						{
							const String key = selectedId.value.ToString();
							const bool nodeOpen = IsHierarchyNodeOpen(key, "##node");
							if (nodeOpen != expand)
							{
								SetHierarchyNodeOpen(key, "##node", expand);
								if (inputAlt)
								{
									setSceneDescendantsOpen(selectedObject.value, expand);
								}
							}
						}
					}
				}
			}
			else
			{
				auto object = scene.GameObjectById(activeId);
				if (object)
				{
					auto persistentId = scene.PersistentId(object.value);
					auto children = scene.ChildrenOf(object.value);
					if (persistentId && children)
					{
						const String key = persistentId.value.ToString();
						const bool nodeOpen = IsHierarchyNodeOpen(key, "##node");
						if (expand && !children.value.empty() && !nodeOpen && !filtering)
						{
							SetHierarchyNodeOpen(key, "##node", true);
							if (inputAlt)
							{
								setSceneDescendantsOpen(object.value, true);
							}
						}
						else if (expand)
						{
							const auto current =
							    std::find_if(visibleRows.begin(), visibleRows.end(),
							                 [&](const EditorSelectionEntry& row) { return row.objectId == activeId; });
							for (auto row = current == visibleRows.end() ? visibleRows.end() : std::next(current);
							     row != visibleRows.end(); ++row)
							{
								auto candidate = scene.GameObjectById(row->objectId);
								auto candidateChildren =
								    candidate ? scene.ChildrenOf(candidate.value)
								              : Result<Vector<GameObject::Ptr>>::Failure("Missing GameObject");
								if (candidateChildren && !candidateChildren.value.empty())
								{
									SelectHierarchyEntry(*row, visibleRows, selection, selected, false,
									                     keyboardFocusTarget);
									break;
								}
							}
						}
						else if (!expand)
						{
							if (!children.value.empty() && nodeOpen && !filtering)
							{
								SetHierarchyNodeOpen(key, "##node", false);
								if (inputAlt)
								{
									setSceneDescendantsOpen(object.value, false);
								}
							}
							else
							{
								auto parent = scene.ParentOf(object.value);
								auto parentId = parent && parent.value
								                    ? scene.PersistentId(parent.value)
								                    : Result<ResourceId>::Failure("GameObject has no parent");
								if (parentId)
								{
									const auto parentEntry =
									    GameObjectSelection(documentId, parentId.value, playSession);
									SelectHierarchyEntry(parentEntry, visibleRows, selection, selected, false,
									                     keyboardFocusTarget);
								}
							}
						}
					}
				}
			}
		}
	}
	if (createRootRequested)
	{
		auto created = createEmptyRoot();
		changed |= static_cast<bool>(created);
		commandDiagnostic = created ? String{} : created.error;
	}
	else if (createChildRequested)
	{
		auto created = createEmptyChild();
		changed |= static_cast<bool>(created);
		commandDiagnostic = created ? String{} : created.error;
	}
	if (showSceneRoots)
	{
		ImGui::Indent();
		for (GameObject::Ptr root : OrderedGameObjects(scene.RootGameObjects(), hierarchyAlphabeticalSort))
		{
			auto drawn = DrawGameObject(
			    scene, root, visibleRows, selection, documentId, playSession, documentRevision, editableScene,
			    searchMatches, filtering && !createRootRequested && !createChildRequested, expandFilteredBranches);
			if (!drawn)
			{
				ImGui::Unindent();
				ImGui::PopStyleVar();
				ImGui::End();
				return drawn;
			}
			changed |= drawn.value;
		}
		ImGui::Unindent();
	}
	if (!pointerOverHierarchyRow)
	{
		Icons::DrawPanelContextMenu("SceneHierarchyPanelActions", open);
	}
	DrawHierarchyRootDropFeedback(
	    documentId, playSession,
	    [&](ResourceId objectId)
	    {
		    auto object = scene.GameObjectById(objectId);
		    if (!object)
		    {
			    return ResourceId{};
		    }
		    auto parent = object.value->Parent();
		    if (!parent)
		    {
			    return ResourceId{};
		    }
		    auto parentId = scene.PersistentId(parent);
		    return parentId ? parentId.value : ResourceId{};
	    },
	    editableScene,
	    [this, &scene, documentId, &changed](const EditorDragSession& drag, HierarchyDropZone zone)
	    {
		    const bool containsAsset =
		        std::any_of(drag.sources.begin(), drag.sources.end(), [](const EditorDragSource& source)
		                    { return source.identity.kind == EditorSelectionKind::Asset; });
		    auto result = containsAsset && assetDropAction ? assetDropAction(scene, drag, {}, zone, documentId)
		                                                   : ApplyHierarchyDrop(scene, drag, {}, zone, documentId);
		    if (result)
		    {
			    MarkDragDropSucceeded();
		    }
		    changed |= static_cast<bool>(result);
		    commandDiagnostic = result ? String{} : result.error;
	    });
	if (!pendingDeleteIds.empty() && deleteObjectsAction)
	{
		auto deleted = deleteObjectsAction(scene, pendingDeleteIds, pendingDeletePrimary);
		changed |= static_cast<bool>(deleted);
		commandDiagnostic = deleted ? String{} : deleted.error;
		pendingDeleteIds.clear();
		pendingDeletePrimary = {};
	}
	if (selection && !selection->entries.empty() && !pointerOverHierarchyRow && !ImGui::IsAnyItemHovered() &&
	    ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
	    !ImGui::GetDragDropPayload())
	{
		if (selection->SelectEntries({}))
		{
			SetLegacySelected(selection, selected);
			ClearSelection();
		}
	}
	if (!commandDiagnostic.empty())
	{
		ImGui::TextWrapped("%s", commandDiagnostic.c_str());
	}
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && hierarchyRowFocused &&
	    !hierarchyInput.WantTextInput && !hierarchyInput.KeyShift && !hierarchyInput.KeyCtrl &&
	    !hierarchyInput.KeyAlt && !hierarchyInput.KeySuper && ImGui::IsKeyPressed(ImGuiKey_F, false) && selection &&
	    selection->PrimaryEntry() && selection->PrimaryEntry()->kind == EditorSelectionKind::GameObject &&
	    selection->PrimaryEntry()->documentId == documentId && selection->PrimaryEntry()->playSession == playSession &&
	    !selection->PrimaryEntry()->IsMissing())
	{
		RequestFocusSelection();
	}
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && hierarchyRowFocused &&
	    !hierarchyInput.WantTextInput && IsHierarchyRenameShortcutPressed() && selection &&
	    selection->entries.size() == 1 && editableScene)
	{
		const auto* primary = selection->PrimaryEntry();
		if (primary && primary->kind == EditorSelectionKind::GameObject && primary->documentId == documentId &&
		    !primary->playSession && !primary->IsMissing())
		{
			auto object = scene.GameObjectById(primary->objectId);
			if (object)
			{
				auto name = object.value->Name();
				if (name)
				{
					renameTarget = primary->objectId;
					std::fill(renameBuffer.begin(), renameBuffer.end(), '\0');
					std::copy_n(name.value.data(), std::min(name.value.size(), renameBuffer.size() - 1),
					            renameBuffer.data());
					renameFocusPending = true;
				}
			}
		}
	}
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput &&
	    (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper) && ImGui::GetIO().KeyShift &&
	    ImGui::IsKeyPressed(ImGuiKey_G, false) && selection && !selection->entries.empty() && editableScene)
	{
		auto created = CreateEmptyParent(scene, selection->entries, documentId);
		commandDiagnostic = created ? String{} : created.error;
		if (created)
		{
			selection->SelectGameObject(documentId, created.value);
			SetLegacySelected(selection, selected);
			changed = true;
		}
	}
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput &&
	    ImGui::IsKeyPressed(ImGuiKey_Delete) && !playSession && deleteObjectsAction && selection &&
	    !selection->entries.empty())
	{
		Vector<ResourceId> ids;
		bool valid = true;
		for (const auto& item : selection->entries)
		{
			valid &= item.kind == EditorSelectionKind::GameObject && item.documentId == documentId &&
			         !item.playSession && !item.IsMissing();
			ids.push_back(item.objectId);
		}
		const auto* primary = selection->PrimaryEntry();
		if (valid)
		{
			auto deleted = deleteObjectsAction(scene, ids, primary ? primary->objectId : ResourceId{});
			changed |= static_cast<bool>(deleted);
		}
	}
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput &&
	    (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper) && ImGui::IsKeyPressed(ImGuiKey_D) && editableScene &&
	    duplicateObjectsAction && selection && !selection->entries.empty())
	{
		bool valid = true;
		Vector<ResourceId> ids;
		for (const auto& item : selection->entries)
		{
			valid &= item.kind == EditorSelectionKind::GameObject && item.documentId == documentId &&
			         !item.playSession && !item.IsMissing();
			ids.push_back(item.objectId);
		}
		const auto* primary = selection->PrimaryEntry();
		if (valid)
		{
			auto duplicated = duplicateObjectsAction(scene, ids, primary ? primary->objectId : ResourceId{});
			changed |= static_cast<bool>(duplicated);
		}
	}
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput &&
	    (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper) && ImGui::GetIO().KeyShift &&
	    ImGui::IsKeyPressed(ImGuiKey_R, false) && selection && !selection->entries.empty())
	{
		auto roots = OutermostPrefabRoots(scene, selection->entries, prefabObjects, documentId);
		if (!roots.empty() && selection->SelectEntries(std::move(roots)))
		{
			SetLegacySelected(selection, selected);
		}
	}
	if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !ImGui::IsAnyItemHovered())
	{
		EditorSelectionContext emptySelection;
		emptySelection.activeDocumentId = documentId;
		emptySelection.revision = selection ? selection->revision : 0;
		contextMenuTarget = EditorCommandContext::Capture(emptySelection, documentId, documentRevision);
	}
	if (ImGui::BeginPopupContextWindow("HierarchyBackground",
	                                   ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
	{
		EditorCommands commands;
		commands.Register(
		    {"hierarchy.create-empty-root",
		     "Create Empty",
		     {},
		     [editableScene](const EditorCommandContext&)
		     { return editableScene ? Result<void>{} : Result<void>::Failure("The current hierarchy is read-only"); },
		     [&createEmptyRoot](const EditorCommandContext&) { return createEmptyRoot(); }});
		EditorSelectionContext emptySelection;
		emptySelection.activeDocumentId = documentId;
		emptySelection.revision = selection ? selection->revision : 0;
		const EditorCommandContext current =
		    EditorCommandContext::Capture(emptySelection, documentId, documentRevision);
		const auto canCreate = contextMenuTarget
		                           ? commands.CanExecute("hierarchy.create-empty-root", *contextMenuTarget, current)
		                           : Result<void>::Failure("The hierarchy menu target is unavailable");
		if (Icons::MenuItem("Create Empty", nullptr, false, static_cast<bool>(canCreate)))
		{
			auto executed = commands.Execute("hierarchy.create-empty-root", *contextMenuTarget, current);
			changed = static_cast<bool>(executed);
		}
		ImGui::EndPopup();
	}
	if (renameClickCandidate && !ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
	{
		renameClickCandidate = {};
		renameClickReleasedAt = -1.0;
	}
	if (renameClickCandidate && renameClickReleasedAt >= 0.0 && ImGui::GetTime() - renameClickReleasedAt >= 0.5)
	{
		const bool stillSelected = selection ? selection->entries.size() == 1 && selection->PrimaryEntry() &&
		                                           selection->PrimaryEntry()->kind == EditorSelectionKind::GameObject &&
		                                           selection->PrimaryEntry()->documentId == documentId &&
		                                           selection->PrimaryEntry()->objectId == renameClickCandidate &&
		                                           !selection->PrimaryEntry()->IsMissing()
		                                     : selected == renameClickCandidate;
		auto target = scene.GameObjectById(renameClickCandidate);
		if (stillSelected && target)
		{
			auto name = target.value->Name();
			if (name)
			{
				renameTarget = renameClickCandidate;
				std::fill(renameBuffer.begin(), renameBuffer.end(), '\0');
				std::copy_n(name.value.data(), std::min(name.value.size(), renameBuffer.size() - 1),
				            renameBuffer.data());
				renameFocusPending = true;
			}
		}
		renameClickCandidate = {};
		renameClickReleasedAt = -1.0;
	}
	if (renameTarget && !scene.GameObjectById(renameTarget))
	{
		renameTarget = {};
		renameFocusPending = false;
	}
	ImGui::PopStyleVar();
	ImGui::End();
	if (selection && pendingSelectionClick.active)
	{
		pendingSelectionClick.ObserveDrag(ImGui::IsMouseDragging(ImGuiMouseButton_Left, 5.0f));
		if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
		{
			pendingSelectionClick.Finish(*selection, pendingClickHovered);
			SetLegacySelected(selection, selected);
		}
		else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
		{
			pendingSelectionClick.Cancel();
		}
	}
	if (selection)
	{
		auto reconciled = selection->entries;
		for (auto& entry : reconciled)
		{
			if (entry.kind == EditorSelectionKind::GameObject && entry.documentId == documentId &&
			    entry.playSession == playSession)
			{
				entry.missing = !scene.GameObjectById(entry.objectId);
			}
		}
		selection->ReconcileEntries(std::move(reconciled));
		SetLegacySelected(selection, selected);
	}
	if (selected)
	{
		auto selectedObject = SelectedGameObject(scene);
		if (!selectedObject)
		{
			ClearSelection();
		}
	}
	return Result<bool>::Success(changed);
}
} // namespace Ursa::Editor
