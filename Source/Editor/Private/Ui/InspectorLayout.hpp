#pragma once

#include <Ui/EditorIcons.hpp>
#include <algorithm>
#include <cmath>
#include <imgui.h>
#include <imgui_internal.h>

namespace Ursa::Editor::InspectorLayout
{
// Dimensions are ImGui window units. Font scaling is already per viewport.
struct Columns
{
	float label;
	float field;
	bool stacked;
};

inline Columns Measure(float width, float fontSize, float minimumField = 0.f)
{
	width = std::max(0.f, width);
	const float gap = std::ceil(fontSize * 0.35f);
	const float available = width - std::max(minimumField, fontSize * 5.f) - gap;
	if (available < fontSize * 4.f)
	{
		return {width, width, true};
	}
	const float label = std::floor(std::min({available, width * 0.38f, fontSize * 11.f}));
	return {label, width - gap - label, false};
}

class Density
{
public:
	Density()
	{
		const float scale = ImGui::GetFontSize() / 17.f;
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.f * scale, 1.f * scale));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.f * scale, 3.f * scale));
		ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 2.f * scale);
	}

	~Density()
	{
		ImGui::PopStyleVar(3);
	}

	Density(const Density&) = delete;
	Density& operator=(const Density&) = delete;
};

inline void Label(const char* text, float width, const char* tooltip = nullptr)
{
	const char* end = ImGui::FindRenderedTextEnd(text);
	const ImVec2 size = ImGui::CalcTextSize(text, end);
	const ImVec2 start = ImGui::GetCursorScreenPos();
	const float height = ImGui::GetFrameHeight();
	ImGui::Dummy({width, height});
	const ImVec2 upper{start.x, start.y + std::floor((height - size.y) * 0.5f)};
	const ImVec2 lower{start.x + width, start.y + height};
	ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), upper, lower, lower.x, text, end, &size);
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort) && (size.x > width || (tooltip && *tooltip)))
	{
		ImGui::SetTooltip("%s", tooltip && *tooltip ? tooltip : text);
	}
}

inline void Prefix(const char* label, int axes = 0, const char* tooltip = nullptr)
{
	if (ImGui::FindRenderedTextEnd(label) == label)
	{
		return;
	}
	const float width = ImGui::GetContentRegionAvail().x;
	const float origin = ImGui::GetCursorPosX();
	const auto columns = Measure(width, ImGui::GetFontSize(), axes * ImGui::GetFontSize() * 3.4f);
	Label(label, columns.label, tooltip);
	if (!columns.stacked)
	{
		ImGui::SameLine(0.f, width - columns.label - columns.field);
	}
	else
	{
		ImGui::SetCursorPosX(origin);
	}
	ImGui::SetNextItemWidth(columns.field);
}

inline bool DragFloat(const char* label, float* value, float speed, float minimum, float maximum,
                      const char* format = "%.5g")
{
	ImGui::PushID(label);
	Prefix(label);
	const bool changed = ImGui::DragFloat("##Value", value, speed, minimum, maximum, format);
	ImGui::PopID();
	return changed;
}

inline void Axis(int index, int count)
{
	const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
	if (index > 0)
	{
		ImGui::SameLine(0.f, gap);
	}
	const float remaining = ImGui::GetContentRegionAvail().x;
	const float cell = std::floor((remaining + gap) / (count - index)) - gap;
	const float axis = std::ceil(ImGui::GetFontSize() * 0.8f);
	if (cell > axis + 1.8f * ImGui::GetFontSize())
	{
		constexpr const char* names[] = {"X", "Y", "Z", "W"};
		Label(names[index], axis);
		ImGui::SameLine(0.f, 0.f);
		ImGui::SetNextItemWidth(cell - axis);
	}
	else
	{
		ImGui::SetNextItemWidth(std::max(1.f, cell));
	}
}

inline bool Header(Icons::Icon icon, const char* title)
{
	Icons::Inline(icon);
	ImGui::SameLine();
	const float reserved = std::max(28.f, ImGui::GetFrameHeight()) + ImGui::GetStyle().ItemSpacing.x;
	const float width = std::max(1.f, ImGui::GetContentRegionAvail().x - reserved);
	const ImVec2 start = ImGui::GetCursorScreenPos();
	const float height = ImGui::GetFrameHeight();
	const ImGuiID id = ImGui::GetID(title);
	auto* state = ImGui::GetStateStorage();
	bool open = state->GetInt(id, 1) != 0;
	if (ImGui::InvisibleButton(title, {width, height}, ImGuiButtonFlags_EnableNav))
	{
		open = !open;
		state->SetInt(id, open);
	}
	const ImVec2 end{start.x + width, start.y + height};
	auto* draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(start, end,
	                    ImGui::GetColorU32(ImGui::IsItemHovered() ? ImGuiCol_HeaderHovered : ImGuiCol_FrameBg));
	ImGui::RenderArrow(draw, {start.x + 2.f, start.y + height * 0.18f}, ImGui::GetColorU32(ImGuiCol_Text),
	                   open ? ImGuiDir_Down : ImGuiDir_Right, 0.75f);
	ImGui::RenderTextEllipsis(draw, {start.x + height, start.y + ImGui::GetStyle().FramePadding.y}, end, end.x, title,
	                          ImGui::FindRenderedTextEnd(title), nullptr);
	return open;
}
} // namespace Ursa::Editor::InspectorLayout
