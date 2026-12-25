#pragma once

#include <Assets/ProjectBrowserModel.hpp>
#include <utility>

namespace Ursa::Editor
{
EditorSelectionEntry ProjectBrowserAssetSelection(const ProjectBrowserEntry& asset, UInt64 localFileId = 0,
                                                  const String& resourceKind = {});
String FoldProjectBrowserSearchToken(String value);
bool ProjectBrowserSearchHasFilter(const String& query, const String& filter);
String ToggleProjectBrowserSearchFilter(const String& query, const String& filter);
Vector<std::pair<String, String>> ProjectBrowserSearchTypeFilters(const AssetDatabase* database);
Vector<String> CollectProjectBrowserLabels(const ProjectBrowserModel& model);
Vector<EditorSelectionEntry> BuildProjectBrowserVisibleRows(const ProjectBrowserModel& model, const String& folder,
                                                            const String& search,
                                                            const Map<String, bool>& expandedAssets);
} // namespace Ursa::Editor
