#include <Scene/EditorHierarchyViewState.hpp>
#include <Core/StringInterop.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <exception>
#include <functional>

namespace Ursa::Editor
{
bool EditorHierarchyViewState::SceneObjectVisible(ResourceId id) const
{
	const auto found = std::find_if(sceneVisibilityOverrides.begin(), sceneVisibilityOverrides.end(),
	                                [&](const auto& entry) { return entry.first == id; });
	return found == sceneVisibilityOverrides.end() || found->second;
}

bool EditorHierarchyViewState::SceneObjectPickable(ResourceId id) const
{
	const auto found = std::find_if(scenePickabilityOverrides.begin(), scenePickabilityOverrides.end(),
	                                [&](const auto& entry) { return entry.first == id; });
	return found == scenePickabilityOverrides.end() || found->second;
}

void EditorHierarchyViewState::SetDefaultParent(ResourceId documentId, ResourceId objectId)
{
	defaultParentDocument = documentId;
	defaultParent = objectId;
}

void EditorHierarchyViewState::ClearDefaultParent()
{
	defaultParent = {};
	defaultParentDocument = {};
}

ResourceId EditorHierarchyViewState::DefaultParent(const Scene& scene, ResourceId documentId) const
{
	if (!defaultParent || defaultParentDocument != documentId || !scene.GameObjectById(defaultParent))
	{
		return {};
	}
	return defaultParent;
}

void EditorHierarchyViewState::ToggleSceneObjectVisibility(Scene& scene, const GameObject::Ptr& object,
                                                           bool onlyThisObject)
{
	ToggleSceneObjectsVisibility(scene, Vector<GameObject::Ptr>{object}, onlyThisObject);
}

void EditorHierarchyViewState::ToggleSceneObjectsVisibility(Scene& scene, const Vector<GameObject::Ptr>& objects,
                                                            bool onlyThisObject)
{
	Vector<ResourceId> affected;
	const auto addId = [&](ResourceId id)
	{
		if (id && std::find(affected.begin(), affected.end(), id) == affected.end())
		{
			affected.push_back(id);
		}
	};
	std::function<void(const GameObject::Ptr&)> appendTree = [&](const GameObject::Ptr& object)
	{
		if (!object)
		{
			return;
		}
		auto id = scene.PersistentId(object);
		if (id)
		{
			addId(id.value);
		}
		if (onlyThisObject)
		{
			return;
		}
		auto children = scene.ChildrenOf(object);
		if (children)
		{
			for (const auto& child : children.value)
			{
				appendTree(child);
			}
		}
	};
	for (const auto& object : objects)
	{
		appendTree(object);
	}
	if (affected.empty())
	{
		return;
	}
	const bool allVisible =
	    std::all_of(affected.begin(), affected.end(), [&](ResourceId id) { return SceneObjectVisible(id); });
	const bool visible = !allVisible;
	for (const ResourceId id : affected)
	{
		const auto found = std::find_if(sceneVisibilityOverrides.begin(), sceneVisibilityOverrides.end(),
		                                [&](const auto& entry) { return entry.first == id; });
		if (found == sceneVisibilityOverrides.end())
		{
			sceneVisibilityOverrides.emplace_back(id, visible);
		}
		else
		{
			found->second = visible;
		}
	}
	++sceneViewOverridesRevision;
}

void EditorHierarchyViewState::ToggleSceneObjectPickability(Scene& scene, const GameObject::Ptr& object,
                                                            bool onlyThisObject)
{
	ToggleSceneObjectsPickability(scene, Vector<GameObject::Ptr>{object}, onlyThisObject);
}

void EditorHierarchyViewState::ToggleSceneObjectsPickability(Scene& scene, const Vector<GameObject::Ptr>& objects,
                                                             bool onlyThisObject)
{
	Vector<ResourceId> affected;
	const auto addId = [&](ResourceId id)
	{
		if (id && std::find(affected.begin(), affected.end(), id) == affected.end())
		{
			affected.push_back(id);
		}
	};
	std::function<void(const GameObject::Ptr&)> appendTree = [&](const GameObject::Ptr& object)
	{
		if (!object)
		{
			return;
		}
		auto id = scene.PersistentId(object);
		if (id)
		{
			addId(id.value);
		}
		if (onlyThisObject)
		{
			return;
		}
		auto children = scene.ChildrenOf(object);
		if (children)
		{
			for (const auto& child : children.value)
			{
				appendTree(child);
			}
		}
	};
	for (const auto& object : objects)
	{
		appendTree(object);
	}
	if (affected.empty())
	{
		return;
	}
	const bool allPickable =
	    std::all_of(affected.begin(), affected.end(), [&](ResourceId id) { return SceneObjectPickable(id); });
	const bool pickable = !allPickable;
	for (const ResourceId id : affected)
	{
		const auto found = std::find_if(scenePickabilityOverrides.begin(), scenePickabilityOverrides.end(),
		                                [&](const auto& entry) { return entry.first == id; });
		if (found == scenePickabilityOverrides.end())
		{
			scenePickabilityOverrides.emplace_back(id, pickable);
		}
		else
		{
			found->second = pickable;
		}
	}
	++sceneViewOverridesRevision;
}

Vector<ResourceId> EditorHierarchyViewState::SceneVisibilityExclusions(const Scene& scene) const
{
	Vector<ResourceId> excluded;
	std::function<void(const GameObject::Ptr&)> collect = [&](const GameObject::Ptr& object)
	{
		if (!object)
		{
			return;
		}
		auto id = scene.PersistentId(object);
		if (id && !SceneObjectVisible(id.value))
		{
			excluded.push_back(id.value);
		}
		auto children = scene.ChildrenOf(object);
		if (children)
		{
			for (const auto& child : children.value)
			{
				collect(child);
			}
		}
	};
	for (const auto& root : scene.RootGameObjects())
	{
		collect(root);
	}
	return excluded;
}

String EditorHierarchyViewState::SerializeSceneViewOverrides(const Scene& scene) const
{
	Vector<ResourceId> sceneIds;
	std::function<void(const GameObject::Ptr&)> collect = [&](const GameObject::Ptr& object)
	{
		if (!object)
		{
			return;
		}
		const auto id = scene.PersistentId(object);
		if (id)
		{
			sceneIds.push_back(id.value);
		}
		const auto children = scene.ChildrenOf(object);
		if (children)
		{
			for (const auto& child : children.value)
			{
				collect(child);
			}
		}
	};
	for (const auto& root : scene.RootGameObjects())
	{
		collect(root);
	}

	nlohmann::json json = {
	    {"version", 1}, {"visibility", nlohmann::json::array()}, {"pickability", nlohmann::json::array()}};
	for (const auto& entry : sceneVisibilityOverrides)
	{
		if (std::find(sceneIds.begin(), sceneIds.end(), entry.first) != sceneIds.end() && !entry.second)
		{
			json["visibility"].push_back(ToStdString(entry.first.ToString()));
		}
	}
	for (const auto& entry : scenePickabilityOverrides)
	{
		if (std::find(sceneIds.begin(), sceneIds.end(), entry.first) != sceneIds.end() && !entry.second)
		{
			json["pickability"].push_back(ToStdString(entry.first.ToString()));
		}
	}
	return ToUrsaString(json.dump(2));
}

Result<void> EditorHierarchyViewState::RestoreSceneViewOverrides(Scene& scene, const String& text)
{
	try
	{
		const auto json = nlohmann::json::parse(ToStdString(text));
		if (json.at("version").get<int>() != 1 || !json.at("visibility").is_array() ||
		    !json.at("pickability").is_array())
		{
			return Result<void>::Failure("Unsupported Scene view state version");
		}
		Vector<ResourceId> sceneIds;
		std::function<void(const GameObject::Ptr&)> collect = [&](const GameObject::Ptr& object)
		{
			if (!object)
			{
				return;
			}
			const auto id = scene.PersistentId(object);
			if (id)
			{
				sceneIds.push_back(id.value);
			}
			const auto children = scene.ChildrenOf(object);
			if (children)
			{
				for (const auto& child : children.value)
				{
					collect(child);
				}
			}
		};
		for (const auto& root : scene.RootGameObjects())
		{
			collect(root);
		}

		auto restore = [&](const nlohmann::json& values, auto& overrides)
		{
			overrides.erase(
			    std::remove_if(overrides.begin(), overrides.end(), [&](const auto& entry)
			                   { return std::find(sceneIds.begin(), sceneIds.end(), entry.first) != sceneIds.end(); }),
			    overrides.end());
			for (const auto& value : values)
			{
				const auto id = ResourceId::Parse(ToUrsaString(value.get<std::string>()));
				if (id && std::find(sceneIds.begin(), sceneIds.end(), id.value) != sceneIds.end())
				{
					overrides.emplace_back(id.value, false);
				}
			}
		};
		restore(json.at("visibility"), sceneVisibilityOverrides);
		restore(json.at("pickability"), scenePickabilityOverrides);
		return {};
	}
	catch (const std::exception& error)
	{
		return Result<void>::Failure(String("Cannot parse Scene view state: ") + ToUrsaString(error.what()));
	}
}
} // namespace Ursa::Editor
