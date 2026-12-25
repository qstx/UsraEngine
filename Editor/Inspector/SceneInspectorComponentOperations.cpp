#include <Inspector/SceneInspectorComponentOperations.hpp>

#include <Assets/SceneDraft.hpp>
#include <Core/StringInterop.hpp>
#include <Inspector/SceneInspectorPrefabOverrides.hpp>
#include <Serialization/SerializedObject.hpp>
#include <algorithm>
#include <functional>

namespace Ursa::Editor
{
using SerializedJson = nlohmann::json;
using GroupCommitObserver = SceneInspectorGroupCommitObserver;

Result<Component*> PasteComponentAsNew(ComponentEditors& componentEditors, const String& type,
                                       const SerializedJson& payload, ComponentInspectorContext& context,
                                       ComponentRegistry& registry, ComponentLoadContext& loadContext, Scene* scene)
{
	if (!payload.is_object() || !payload.contains("fields") || !payload["fields"].is_object())
	{
		return Result<Component*>::Failure("Copied component data has no serialized fields");
	}
	const String factoryType =
	    type.compare(0, 7, "native:") == 0 || type.compare(0, 7, "script:") == 0 ? type.substr(7) : type;
	auto created = componentEditors.Create(factoryType, context);
	if (!created)
	{
		return created;
	}
	Component* component = created.value;
	const auto rollback = [&]()
	{
		if (scene)
		{
			auto id = scene->ComponentByPersistentId(component->PersistentId());
			if (id)
			{
				scene->RemoveComponent(id.value);
			}
		}
		else if (const auto owner = component->GetGameObject())
		{
			owner->RemoveComponent(component);
		}
	};
	ComponentSaveContext saveContext;
	saveContext.scene = scene;
	saveContext.serialization = &loadContext;
	auto serialized = SerializedObject::Create(*component, registry, loadContext, saveContext);
	if (!serialized)
	{
		rollback();
		return Result<Component*>::Failure(serialized.error);
	}
	Vector<SerializedObject*> targets{serialized.value.get()};
	auto group = SerializedObjectGroup::Create(std::move(targets));
	if (!group)
	{
		rollback();
		return Result<Component*>::Failure(group.error);
	}
	const auto current = group.value.TargetSnapshot(0);
	if (!current || !current.value.contains("Fields") || !current.value["Fields"].is_object())
	{
		rollback();
		return Result<Component*>::Failure(current ? "New component has no writable serialized fields" : current.error);
	}
	const auto editablePaths = group.value.CommonPropertyPaths();
	for (auto field = payload["fields"].begin(); field != payload["fields"].end(); ++field)
	{
		if (!current.value["Fields"].contains(field.key()))
		{
			continue;
		}
		String escapedField = ToUrsaString(field.key());
		for (Size offset = 0; (offset = escapedField.find('~', offset)) != String::npos; offset += 2)
		{
			escapedField.replace(offset, 1, "~0");
		}
		for (Size offset = 0; (offset = escapedField.find('/', offset)) != String::npos; offset += 2)
		{
			escapedField.replace(offset, 1, "~1");
		}
		const String path = "/Fields/" + escapedField;
		if (std::find(editablePaths.begin(), editablePaths.end(), path) == editablePaths.end())
		{
			continue;
		}
		auto set = group.value.SetValue(path, field.value());
		if (!set)
		{
			rollback();
			return Result<Component*>::Failure(set.error);
		}
	}
	auto applied = group.value.Apply();
	if (!applied)
	{
		rollback();
		return Result<Component*>::Failure(applied.error);
	}
	return Result<Component*>::Success(component);
}

Result<bool> ResetComponentToDefaults(Component& component, const String& type, ComponentEditors& componentEditors,
                                      ComponentInspectorContext& context, ComponentRegistry& registry,
                                      ComponentLoadContext& loadContext, SceneDraft* draft, Scene* scene)
{
	const auto* descriptor = componentEditors.FindType(type);
	if (!descriptor || !component.GetGameObject())
	{
		return Result<bool>::Failure("This component has no registered default factory");
	}

	const auto defaultObject = GameObject::Create("Default Component Values");
	ComponentInspectorContext defaultsContext = context;
	defaultsContext.object = defaultObject;
	defaultsContext.roots = {defaultObject};
	defaultsContext.targets.clear();
	defaultsContext.primaryIndex = 0;
	defaultsContext.scene = nullptr;
	defaultsContext.selection = nullptr;
	defaultsContext.prefab = nullptr;
	defaultsContext.documentId = {};
	auto defaultsComponent = descriptor->create(defaultsContext);
	if (!defaultsComponent || !defaultsComponent.value)
	{
		return Result<bool>::Failure(defaultsComponent ? "Component factory returned no default component"
		                                               : defaultsComponent.error);
	}

	SerializedJson defaultFields;
	const bool defaultEnabled = defaultsComponent.value->IsEnabled();
	{
		ComponentSaveContext saveContext;
		saveContext.serialization = &loadContext;
		auto serialized = SerializedObject::Create(*defaultsComponent.value, registry, loadContext, saveContext);
		if (!serialized)
		{
			return Result<bool>::Failure(serialized.error);
		}
		const auto snapshot = serialized.value->Snapshot();
		if (!snapshot.contains("Fields") || !snapshot.at("Fields").is_object())
		{
			return Result<bool>::Failure("Default component has no serialized fields");
		}
		defaultFields = snapshot.at("Fields");
	}
	ComponentSaveContext saveContext;
	saveContext.scene = scene;
	saveContext.serialization = &loadContext;
	auto serialized = SerializedObject::Create(component, registry, loadContext, saveContext);
	if (!serialized)
	{
		return Result<bool>::Failure(serialized.error);
	}
	Vector<SerializedObject*> targets{serialized.value.get()};
	auto group = SerializedObjectGroup::Create(std::move(targets));
	if (!group)
	{
		return Result<bool>::Failure(group.error);
	}
	const auto current = group.value.TargetSnapshot(0);
	if (!current || !current.value.contains("Fields") || !current.value.at("Fields").is_object())
	{
		return Result<bool>::Failure(current ? "Component has no serialized fields" : current.error);
	}

	Vector<String> changedPaths;
	const auto editablePaths = group.value.CommonPropertyPaths();
	for (auto field = defaultFields.begin(); field != defaultFields.end(); ++field)
	{
		if (!current.value.at("Fields").contains(field.key()))
		{
			continue;
		}
		String escapedField = ToUrsaString(field.key());
		for (Size offset = 0; (offset = escapedField.find('~', offset)) != String::npos; offset += 2)
		{
			escapedField.replace(offset, 1, "~0");
		}
		for (Size offset = 0; (offset = escapedField.find('/', offset)) != String::npos; offset += 2)
		{
			escapedField.replace(offset, 1, "~1");
		}
		const String path = "/Fields/" + escapedField;
		if (std::find(editablePaths.begin(), editablePaths.end(), path) == editablePaths.end())
		{
			continue;
		}
		auto set = group.value.SetValue(path, field.value());
		if (!set)
		{
			return Result<bool>::Failure(set.error);
		}
		changedPaths.push_back(path);
	}
	const auto changedTargets = group.value.PendingTargetChanges();
	GroupCommitObserver commitObserver;
	if (!changedPaths.empty())
	{
		Vector<Component*> componentTargets{&component};
		auto commit = MakePrefabOverrideCommit(draft, scene, {}, &componentTargets);
		if (!commit)
		{
			return Result<bool>::Failure(commit.error);
		}
		commitObserver = std::move(commit.value);
	}
	auto applied = group.value.Apply();
	if (!applied)
	{
		return Result<bool>::Failure(applied.error);
	}
	const bool enabledChanged = component.SupportsEnabled() && component.IsEnabled() != defaultEnabled;
	if (enabledChanged)
	{
		auto enabled = component.SetEnabled(defaultEnabled);
		if (!enabled)
		{
			return Result<bool>::Failure(enabled.error);
		}
	}
	if (!changedPaths.empty())
	{
		if (commitObserver)
		{
			for (const String& path : changedPaths)
			{
				auto committed = commitObserver(group.value, path, changedTargets);
				if (!committed)
				{
					return Result<bool>::Failure(committed.error);
				}
			}
		}
	}
	return Result<bool>::Success(
	    enabledChanged || std::any_of(changedTargets.begin(), changedTargets.end(), [](bool value) { return value; }));
}

Result<void> AddComponentToSelection(const Vector<GameObject::Ptr>& selectedObjects, ComponentEditors& componentEditors,
                                     const String& type, const ComponentInspectorContext& baseContext)
{
	if (selectedObjects.empty())
	{
		return Result<void>::Failure("Select at least one GameObject before adding a component");
	}
	Set<GameObject*> unique;
	for (const auto& object : selectedObjects)
	{
		if (!object || !unique.insert(object.get()).second)
		{
			return Result<void>::Failure("Component selection contains an empty or duplicate GameObject");
		}
	}
	const auto* descriptor = componentEditors.FindType(type);
	if (!descriptor)
	{
		return Result<void>::Failure("Unregistered component type " + type);
	}
	for (const auto& object : selectedObjects)
	{
		ComponentInspectorContext validation = baseContext;
		validation.object = object;
		auto available = componentEditors.CanCreate(type, validation);
		if (!available)
		{
			const auto name = object->Name();
			return Result<void>::Failure((name ? name.value : String("GameObject")) + ": " + available.error);
		}
	}

	Vector<std::unique_ptr<Component>> candidates;
	candidates.reserve(selectedObjects.size());
	for (const auto& target : selectedObjects)
	{
		auto staging = GameObject::Create("Component Candidate");
		ComponentInspectorContext context = baseContext;
		context.object = staging;
		auto created = componentEditors.Create(type, context);
		if (!created)
		{
			const auto name = target->Name();
			return Result<void>::Failure((name ? name.value : String("GameObject")) + ": " + created.error);
		}
		auto released = staging->ReleaseDetachedComponent(created.value);
		if (!released)
		{
			return Result<void>::Failure(released.error);
		}
		candidates.push_back(std::move(released.value));
	}

	Vector<Component*> attached;
	attached.reserve(selectedObjects.size());
	for (Size index = 0; index < selectedObjects.size(); ++index)
	{
		auto adopted = selectedObjects[index]->AdoptDetachedComponent(std::move(candidates[index]));
		if (!adopted)
		{
			for (Component* component : attached)
			{
				if (component && component->GetGameObject())
				{
					component->GetGameObject()->RemoveComponent(component);
				}
			}
			return Result<void>::Failure(adopted.error);
		}
		attached.push_back(adopted.value);
	}
	return {};
}

Result<void> RemoveCommonComponentFromSelection(const Vector<GameObject::Ptr>& selectedObjects,
                                                const ComponentTargetGroup& group)
{
	if (selectedObjects.empty() || group.targets.size() != selectedObjects.size())
	{
		return Result<void>::Failure("Common component removal requires one mapped component per selected GameObject");
	}
	Vector<GameObject::Ptr> owners;
	owners.reserve(selectedObjects.size());
	for (Size index = 0; index < selectedObjects.size(); ++index)
	{
		Component* component = group.targets[index];
		if (!selectedObjects[index] || !component || component->GetGameObject().get() != selectedObjects[index].get())
		{
			return Result<void>::Failure("Common component mapping changed before removal");
		}
		owners.push_back(selectedObjects[index]);
	}
	for (Size index = 0; index < group.targets.size(); ++index)
	{
		auto removed = owners[index]->RemoveComponent(group.targets[index]);
		if (!removed)
		{
			return removed;
		}
	}
	return {};
}
} // namespace Ursa::Editor
