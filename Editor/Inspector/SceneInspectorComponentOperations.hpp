#pragma once

#include <Scene/ComponentEditors.hpp>
#include <nlohmann/json.hpp>

namespace Ursa::Editor
{
class SceneDraft;

Result<Component*> PasteComponentAsNew(ComponentEditors& componentEditors, const String& type,
                                       const nlohmann::json& payload, ComponentInspectorContext& context,
                                       ComponentRegistry& registry, ComponentLoadContext& loadContext, Scene* scene);
Result<bool> ResetComponentToDefaults(Component& component, const String& type, ComponentEditors& componentEditors,
                                      ComponentInspectorContext& context, ComponentRegistry& registry,
                                      ComponentLoadContext& loadContext, SceneDraft* draft, Scene* scene);
Result<void> AddComponentToSelection(const Vector<GameObject::Ptr>& selectedObjects, ComponentEditors& componentEditors,
                                     const String& type, const ComponentInspectorContext& baseContext = {});
Result<void> RemoveCommonComponentFromSelection(const Vector<GameObject::Ptr>& selectedObjects,
                                                const ComponentTargetGroup& group);
} // namespace Ursa::Editor
