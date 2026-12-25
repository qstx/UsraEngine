#include <Inspector/SceneInspectorObjectOperations.hpp>

#include <Assets/SceneDraft.hpp>
#include <Core/StringInterop.hpp>
#include <Scene/EditorHierarchy.hpp>
#include <Serialization/PrefabAsset.hpp>
#include <Serialization/PrefabResource.hpp>
#include <Serialization/SceneResource.hpp>
#include <algorithm>
#include <functional>
#include <memory>

namespace Ursa::Editor
{
Result<void> DeleteSceneObjects(Scene& scene, const Vector<ResourceId>& selectedIds, ResourceId,
                                ComponentRegistry& registry, SceneDraft& draft, EditorSelectionContext* selection)
{
	Set<String> selectedIdsText;
	for (const auto& id : selectedIds)
	{
		if (id)
		{
			selectedIdsText.insert(id.ToString());
		}
	}
	Vector<GameObject::Ptr> roots;
	Set<String> unique;
	for (const auto& id : selectedIds)
	{
		if (!id || !unique.insert(id.ToString()).second)
		{
			continue;
		}
		auto object = scene.GameObjectById(id);
		if (!object)
		{
			return Result<void>::Failure(object.error);
		}
		auto parent = scene.ParentOf(object.value);
		if (!parent)
		{
			return Result<void>::Failure(parent.error);
		}
		bool covered = false;
		for (auto ancestor = parent.value; ancestor;)
		{
			if (selectedIdsText.count(ancestor->Id().ToString()))
			{
				covered = true;
				break;
			}
			auto next = scene.ParentOf(ancestor);
			if (!next)
			{
				return Result<void>::Failure(next.error);
			}
			ancestor = next.value;
		}
		if (!covered)
		{
			roots.push_back(object.value);
		}
	}
	if (roots.empty())
	{
		return Result<void>::Failure("Select at least one editable GameObject to delete");
	}
	Set<String> deletedObjects;
	Set<String> deletedComponents;
	std::function<Result<void>(const GameObject::Ptr&)> collect = [&](const GameObject::Ptr& object) -> Result<void>
	{
		deletedObjects.insert(object->Id().ToString());
		auto components = scene.ComponentsOf(object);
		if (!components)
		{
			return Result<void>::Failure(components.error);
		}
		for (ComponentId component : components.value)
		{
			auto id = scene.ComponentPersistentId(component);
			if (!id)
			{
				return Result<void>::Failure(id.error);
			}
			deletedComponents.insert(id.value.ToString());
		}
		for (const auto& child : object->Children())
		{
			auto result = collect(child);
			if (!result)
			{
				return result;
			}
		}
		return {};
	};
	for (const auto& root : roots)
	{
		auto result = collect(root);
		if (!result)
		{
			return result;
		}
	}
	const MaterialIdResolver resolver = [&draft](const std::shared_ptr<MaterialInstance>& material)
	{ return draft.MaterialId(material); };
	auto document = EncodeSceneDocument("delete.ursascene", ResourceId::Generate(), scene, registry, resolver);
	if (!document)
	{
		return Result<void>::Failure(document.error);
	}
	std::function<Result<void>(const nlohmann::json&, bool, const String&)> inspectReferences =
	    [&](const nlohmann::json& value, bool ownerDeleted, const String& location) -> Result<void>
	{
		if (value.is_array())
		{
			for (Ursa::Size index = 0; index < value.size(); ++index)
			{
				auto result =
				    inspectReferences(value[index], ownerDeleted, location + "/" + ToUrsaString(std::to_string(index)));
				if (!result)
				{
					return result;
				}
			}
		}
		else if (value.is_object())
		{
			if (value.contains("$ursaReference") && value["$ursaReference"].is_object())
			{
				const auto& reference = value["$ursaReference"];
				if (reference.contains("Kind") && reference["Kind"].is_string() && reference.contains("Id") &&
				    reference["Id"].is_string())
				{
					const String kind = ToUrsaString(reference["Kind"].get<std::string>());
					const String target = ToUrsaString(reference["Id"].get<std::string>());
					const bool dangling = kind == "GameObject"  ? deletedObjects.count(target) != 0
					                      : kind == "Component" ? deletedComponents.count(target) != 0
					                                            : false;
					if (dangling && !ownerDeleted)
					{
						return Result<void>::Failure("Cannot delete referenced " + kind + " " + target +
						                             ": serialized reference at " + location);
					}
				}
			}
			for (const auto& entry : value.items())
			{
				auto result =
				    inspectReferences(entry.value(), ownerDeleted, location + "/" + ToUrsaString(entry.key()));
				if (!result)
				{
					return result;
				}
			}
		}
		return {};
	};
	for (const auto& object : document.value["gameObjects"])
	{
		const String ownerId = ToUrsaString(object["id"].get<std::string>());
		for (const auto& component : object["components"])
		{
			const String type = ToUrsaString(component["type"].get<std::string>());
			auto checked =
			    inspectReferences(component["data"], deletedObjects.count(ownerId) != 0, ownerId + "/" + type);
			if (!checked)
			{
				return checked;
			}
		}
	}
	LinkedSceneResource* linked = draft.LinkedScene();
	const auto linkedBefore = linked ? linked->document : nlohmann::json{};
	if (linked)
	{
		Vector<ResourceId> deletedObjectIds;
		for (const auto& id : deletedObjects)
		{
			auto parsed = ResourceId::Parse(id);
			if (!parsed)
			{
				return Result<void>::Failure(parsed.error);
			}
			deletedObjectIds.push_back(parsed.value);
		}
		auto updated = RecordPrefabDeletionOverrides(*linked, deletedObjectIds);
		if (!updated)
		{
			return updated;
		}
	}
	for (const auto& root : roots)
	{
		auto removed = scene.DestroyGameObject(root);
		if (!removed)
		{
			if (linked)
			{
				linked->document = linkedBefore;
			}
			return removed;
		}
	}
	if (selection)
	{
		Vector<EditorSelectionEntry> survivors;
		for (const auto& entry : selection->entries)
		{
			if (entry.kind == EditorSelectionKind::GameObject && entry.documentId == selection->activeDocumentId &&
			    deletedObjects.count(entry.objectId.ToString()) == 0)
			{
				survivors.push_back(entry);
			}
		}
		selection->ReconcileEntries(std::move(survivors));
	}
	return {};
}

Result<void> DuplicateSceneObjects(Scene& scene, const Vector<ResourceId>& selectedIds, ResourceId primaryId,
                                   ComponentRegistry& registry, EditorDocuments& documents, SceneDraft& draft,
                                   EditorSelectionContext* selection, ResourceId parentOverride,
                                   const PrefabAsset* prefabSnapshot, std::shared_ptr<PrefabAsset>* capturedSnapshot,
                                   bool captureOnly, Vector<Mat4>* capturedWorldTransforms,
                                   const Vector<Mat4>* sourceWorldTransforms)
{
	struct Target
	{
		GameObject::Ptr object;
		GameObject::Ptr parent;
		Ursa::Size siblingIndex;
		bool append = false;
	};

	Vector<Target> targets;
	GameObject::Ptr pasteParent;
	if (parentOverride)
	{
		auto parent = scene.GameObjectById(parentOverride);
		if (!parent)
		{
			return Result<void>::Failure(parent.error);
		}
		pasteParent = parent.value;
	}
	Vector<GameObject::Ptr> roots;
	Ursa::Size primaryIndex = 0;
	if (prefabSnapshot)
	{
		if (!prefabSnapshot->Root())
		{
			return Result<void>::Failure("The copied GameObject snapshot is empty");
		}
		roots = prefabSnapshot->Root()->Children();
		if (roots.empty())
		{
			return Result<void>::Failure("The copied GameObject snapshot has no root objects");
		}
		GameObject::Ptr anchor;
		if (!pasteParent && selection && !selection->entries.empty())
		{
			const auto* entry = selection->PrimaryEntry();
			if (entry && entry->kind == EditorSelectionKind::GameObject &&
			    entry->documentId == selection->activeDocumentId && !entry->playSession && !entry->IsMissing())
			{
				auto selectedObject = scene.GameObjectById(entry->objectId);
				if (selectedObject)
				{
					anchor = selectedObject.value;
				}
			}
		}
		GameObject::Ptr anchorParent;
		Ursa::Size anchorIndex = 0;
		if (anchor)
		{
			auto parent = scene.ParentOf(anchor);
			if (!parent)
			{
				return Result<void>::Failure(parent.error);
			}
			anchorParent = parent.value;
			auto siblings = anchorParent ? scene.ChildrenOf(anchorParent)
			                             : Result<Vector<GameObject::Ptr>>::Success(scene.RootGameObjects());
			if (!siblings)
			{
				return Result<void>::Failure(siblings.error);
			}
			auto position = std::find(siblings.value.begin(), siblings.value.end(), anchor);
			if (position == siblings.value.end())
			{
				return Result<void>::Failure("The paste target is no longer in its sibling list");
			}
			anchorIndex = static_cast<Ursa::Size>(position - siblings.value.begin());
		}
		for (Ursa::Size index = 0; index < roots.size(); ++index)
		{
			targets.push_back({{}, pasteParent ? pasteParent : anchorParent, anchorIndex, !anchor && !pasteParent});
			if (roots[index]->Id() == primaryId)
			{
				primaryIndex = index;
			}
		}
	}
	else
	{
		Set<String> selected;
		for (const auto& id : selectedIds)
		{
			if (id)
			{
				selected.insert(id.ToString());
			}
		}
		Set<String> unique;
		for (const auto& id : selectedIds)
		{
			if (!id || !unique.insert(id.ToString()).second)
			{
				continue;
			}
			auto object = scene.GameObjectById(id);
			if (!object)
			{
				return Result<void>::Failure(object.error);
			}
			auto parent = scene.ParentOf(object.value);
			if (!parent)
			{
				return Result<void>::Failure(parent.error);
			}
			bool covered = false;
			for (auto ancestor = parent.value; ancestor;)
			{
				if (selected.count(ancestor->Id().ToString()))
				{
					covered = true;
					break;
				}
				auto next = scene.ParentOf(ancestor);
				if (!next)
				{
					return Result<void>::Failure(next.error);
				}
				ancestor = next.value;
			}
			if (covered)
			{
				continue;
			}
			auto siblings = parent.value ? scene.ChildrenOf(parent.value)
			                             : Result<Vector<GameObject::Ptr>>::Success(scene.RootGameObjects());
			if (!siblings)
			{
				return Result<void>::Failure(siblings.error);
			}
			auto position = std::find(siblings.value.begin(), siblings.value.end(), object.value);
			if (position == siblings.value.end())
			{
				return Result<void>::Failure("A selected GameObject is no longer in its sibling list");
			}
			targets.push_back(
			    {object.value, parent.value, static_cast<Ursa::Size>(position - siblings.value.begin()), false});
		}
		if (targets.empty())
		{
			return Result<void>::Failure("Select at least one editable GameObject to duplicate");
		}
		for (Ursa::Size index = 0; index < targets.size(); ++index)
		{
			roots.push_back(targets[index].object);
			if (targets[index].object->Id() == primaryId)
			{
				primaryIndex = index;
			}
		}
	}
	ComponentLoadContext context(documents.Session());
	if (draft.ContextSetup())
	{
		auto prepared = draft.ContextSetup()(context);
		if (!prepared)
		{
			return prepared;
		}
	}
	const MaterialIdResolver materialId = [&draft](const std::shared_ptr<MaterialInstance>& material)
	{ return draft.MaterialId(material); };
	Result<PrefabAsset> capturedPrefab;
	const PrefabAsset* prefab = prefabSnapshot;
	if (!prefab)
	{
		capturedPrefab = CapturePrefabAsset(ResourceId::Generate(), scene, roots, registry, context, materialId);
		if (!capturedPrefab)
		{
			return Result<void>::Failure(capturedPrefab.error);
		}
		prefab = &capturedPrefab.value;
	}
	if (!prefab->Root() || prefab->Root()->Children().size() != targets.size())
	{
		return Result<void>::Failure("The copied GameObject graph no longer matches the selection");
	}
	if (captureOnly)
	{
		if (!capturedSnapshot)
		{
			return Result<void>::Failure("No destination was provided for the copied GameObject snapshot");
		}
		*capturedSnapshot = std::make_shared<PrefabAsset>(*prefab);
		if (capturedWorldTransforms)
		{
			capturedWorldTransforms->clear();
			capturedWorldTransforms->reserve(roots.size());
			for (const GameObject::Ptr& root : roots)
			{
				auto world = scene.WorldTransform(root);
				if (!world)
				{
					capturedWorldTransforms->clear();
					return Result<void>::Failure(world.error);
				}
				capturedWorldTransforms->push_back(world.value);
			}
		}
		return {};
	}
	context.ClearMappings();
	Set<String> copiedIds;
	std::function<void(const GameObject::Ptr&)> markCopied = [&](const GameObject::Ptr& object)
	{
		copiedIds.insert(object->Id().ToString());
		for (const auto& child : object->Children())
		{
			markCopied(child);
		}
	};
	for (const auto& root : roots)
	{
		markCopied(root);
	}
	std::function<Result<void>(const GameObject::Ptr&)> mapExternal = [&](const GameObject::Ptr& object) -> Result<void>
	{
		if (copiedIds.count(object->Id().ToString()) == 0)
		{
			auto mappedObject = context.MapGameObject(object->Id(), object);
			if (!mappedObject)
			{
				return mappedObject;
			}
			auto components = scene.ComponentsOf(object);
			if (!components)
			{
				return Result<void>::Failure(components.error);
			}
			for (ComponentId componentId : components.value)
			{
				auto identity = scene.ComponentPersistentId(componentId);
				if (!identity)
				{
					return Result<void>::Failure(identity.error);
				}
				auto mappedComponent = context.MapComponent(identity.value, componentId);
				if (!mappedComponent)
				{
					return mappedComponent;
				}
				auto mappedComponentObject =
				    context.MapComponentObject(identity.value, scene.GetComponent(componentId));
				if (!mappedComponentObject)
				{
					return mappedComponentObject;
				}
			}
		}
		for (const auto& child : object->Children())
		{
			auto result = mapExternal(child);
			if (!result)
			{
				return result;
			}
		}
		return {};
	};
	for (const auto& root : scene.RootGameObjects())
	{
		auto mapped = mapExternal(root);
		if (!mapped)
		{
			return mapped;
		}
	}
	auto wrapper = prefab->Instantiate(scene, registry, context, materialId, true);
	if (!wrapper)
	{
		return Result<void>::Failure(wrapper.error);
	}
	auto copies = scene.ChildrenOf(wrapper.value);
	if (!copies || copies.value.size() != targets.size())
	{
		scene.DestroyGameObject(wrapper.value);
		return Result<void>::Failure(copies ? "The duplicate graph is incomplete" : copies.error);
	}
	auto rollback = [&]
	{
		for (const auto& copy : copies.value)
		{
			if (scene.Contains(copy))
			{
				scene.DestroyGameObject(copy);
			}
		}
		if (scene.Contains(wrapper.value))
		{
			scene.DestroyGameObject(wrapper.value);
		}
	};
	if (sourceWorldTransforms && sourceWorldTransforms->size() != copies.value.size())
	{
		rollback();
		return Result<void>::Failure("The copied GameObject transforms do not match the clipboard snapshot");
	}
	Map<String, Ursa::Size> insertedByParent;
	Map<String, Ursa::Size> appendStartIndexByParent;
	for (const Target& target : targets)
	{
		const GameObject::Ptr targetParent = pasteParent ? pasteParent : target.parent;
		if (pasteParent || target.append)
		{
			const String parentKey = targetParent ? targetParent->Id().ToString() : String{};
			if (appendStartIndexByParent.find(parentKey) == appendStartIndexByParent.end())
			{
				auto siblings = targetParent ? scene.ChildrenOf(targetParent)
				                             : Result<Vector<GameObject::Ptr>>::Success(scene.RootGameObjects());
				if (!siblings)
				{
					rollback();
					return Result<void>::Failure(siblings.error);
				}
				appendStartIndexByParent.emplace(parentKey, siblings.value.size());
			}
		}
	}
	for (Ursa::Size index = 0; index < copies.value.size(); ++index)
	{
		const GameObject::Ptr targetParent = pasteParent ? pasteParent : targets[index].parent;
		auto parented = scene.SetParent(copies.value[index], targetParent);
		if (!parented)
		{
			rollback();
			return parented;
		}
		if (sourceWorldTransforms)
		{
			auto transformed =
			    SetSceneGameObjectWorldTransform(scene, copies.value[index], (*sourceWorldTransforms)[index]);
			if (!transformed)
			{
				rollback();
				return transformed;
			}
		}
		const String parentKey = targetParent ? targetParent->Id().ToString() : String{};
		const Ursa::Size inserted = insertedByParent[parentKey]++;
		Ursa::Size insertionIndex = targets[index].siblingIndex + 1 + inserted;
		if (pasteParent || targets[index].append)
		{
			insertionIndex = appendStartIndexByParent[parentKey] + inserted;
		}
		auto reordered = scene.ReorderGameObject(copies.value[index], insertionIndex);
		if (!reordered)
		{
			rollback();
			return reordered;
		}
	}
	auto removedWrapper = scene.DestroyGameObject(wrapper.value);
	if (!removedWrapper)
	{
		rollback();
		return removedWrapper;
	}
	if (selection)
	{
		Vector<EditorSelectionEntry> entries;
		for (const auto& copy : copies.value)
		{
			EditorSelectionEntry entry;
			entry.kind = EditorSelectionKind::GameObject;
			entry.documentId = selection->activeDocumentId;
			entry.objectId = copy->Id();
			entries.push_back(entry);
		}
		if (!selection->SelectEntries(std::move(entries), primaryIndex))
		{
			rollback();
			return Result<void>::Failure("The new objects could not become the active selection");
		}
	}
	return {};
}

Result<void> DeleteGameObjectSelection(Scene& scene, const Vector<ResourceId>& selectedIds, ComponentRegistry& registry,
                                       SceneDraft& draft, EditorSelectionContext* selection)
{
	return DeleteSceneObjects(scene, selectedIds, {}, registry, draft, selection);
}

Result<void> DuplicateGameObjectSelection(Scene& scene, const Vector<ResourceId>& selectedIds, ResourceId primaryId,
                                          ComponentRegistry& registry, EditorDocuments& documents, SceneDraft& draft,
                                          EditorSelectionContext* selection, ResourceId parentOverride,
                                          const PrefabAsset* prefabSnapshot, const Vector<Mat4>* sourceWorldTransforms)
{
	return DuplicateSceneObjects(scene, selectedIds, primaryId, registry, documents, draft, selection, parentOverride,
	                             prefabSnapshot, nullptr, false, nullptr, sourceWorldTransforms);
}

Result<std::shared_ptr<PrefabAsset>> CaptureGameObjectSelection(Scene& scene, const Vector<ResourceId>& selectedIds,
                                                                ResourceId primaryId, ComponentRegistry& registry,
                                                                EditorDocuments& documents, SceneDraft& draft,
                                                                Vector<Mat4>* sourceWorldTransforms)
{
	std::shared_ptr<PrefabAsset> snapshot;
	auto captured = DuplicateSceneObjects(scene, selectedIds, primaryId, registry, documents, draft, nullptr, {},
	                                      nullptr, &snapshot, true, sourceWorldTransforms);
	return captured ? Result<std::shared_ptr<PrefabAsset>>::Success(std::move(snapshot))
	                : Result<std::shared_ptr<PrefabAsset>>::Failure(captured.error);
}

Result<void> RecordPrefabDeletionOverrides(LinkedSceneResource& linked, const Vector<ResourceId>& deletedIds)
{
	Set<String> deleted;
	for (const auto& id : deletedIds)
	{
		if (id)
		{
			deleted.insert(id.ToString());
		}
	}
	Map<String, Vector<String>> prefabDeletes;
	for (const auto& scope : linked.scopedIds)
	{
		for (const auto& mapping : scope.second)
		{
			if (deleted.count(mapping.second) != 0)
			{
				prefabDeletes[scope.first].push_back(mapping.first);
			}
		}
	}
	const auto previous = linked.document;
	for (const auto& instance : prefabDeletes)
	{
		auto instanceId = ResourceId::Parse(instance.first);
		if (!instanceId)
		{
			linked.document = previous;
			return Result<void>::Failure(instanceId.error);
		}
		nlohmann::json removed = nlohmann::json::array();
		if (linked.document.contains("instances") && linked.document["instances"].is_array())
		{
			for (const auto& row : linked.document["instances"])
			{
				if (row.value("id", std::string{}) == ToStdString(instance.first) && row.contains("overrides") &&
				    row["overrides"].is_object() && row["overrides"].contains("deletedGameObjects") &&
				    row["overrides"]["deletedGameObjects"].is_array())
				{
					removed = row["overrides"]["deletedGameObjects"];
					break;
				}
			}
		}
		for (const auto& sourceId : instance.second)
		{
			if (std::find(removed.begin(), removed.end(), ToStdString(sourceId)) == removed.end())
			{
				removed.push_back(ToStdString(sourceId));
			}
		}
		auto changed = SetPrefabStructureOverride(linked, instanceId.value, "deletedGameObjects", removed);
		if (!changed)
		{
			linked.document = previous;
			return changed;
		}
	}
	return {};
}
} // namespace Ursa::Editor
