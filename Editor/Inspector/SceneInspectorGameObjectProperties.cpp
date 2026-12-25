#include <Inspector/SceneInspectorGameObjectProperties.hpp>

#include <Core/StringInterop.hpp>
#include <algorithm>
#include <exception>

namespace Ursa::Editor
{
using SerializedJson = nlohmann::json;

Result<SerializedJson> CaptureGameObjectProperties(const GameObject::Ptr& object)
{
	if (!object)
	{
		return Result<SerializedJson>::Failure("Cannot capture an empty GameObject");
	}
	auto name = object->Name();
	auto active = object->ActiveSelf();
	auto layer = object->Layer();
	auto tag = object->Tag();
	auto isStatic = object->IsStatic();
	auto transform = object->GetLocalTransform();
	if (!name || !active || !layer || !tag || !isStatic || !transform)
	{
		return Result<SerializedJson>::Failure(!name       ? name.error
		                                       : !active   ? active.error
		                                       : !layer    ? layer.error
		                                       : !tag      ? tag.error
		                                       : !isStatic ? isStatic.error
		                                                   : transform.error);
	}
	const auto& value = transform.value;
	return Result<SerializedJson>::Success(
	    {{"Fields",
	      {{"name", ToStdString(name.value)},
	       {"active", active.value},
	       {"layer", layer.value},
	       {"tag", ToStdString(tag.value)},
	       {"static", isStatic.value},
	       {"position", {value.position.x, value.position.y, value.position.z}},
	       {"rotation", {value.rotation.x, value.rotation.y, value.rotation.z, value.rotation.w}},
	       {"scale", {value.scale.x, value.scale.y, value.scale.z}}}},
	     {"FieldTypes",
	      {{"name", {{"Kind", "String"}, {"ElementKind", "Unsupported"}, {"TypeName", "System.String"}}},
	       {"active", {{"Kind", "Boolean"}, {"ElementKind", "Unsupported"}, {"TypeName", "System.Boolean"}}},
	       {"layer", {{"Kind", "UnsignedInteger"}, {"ElementKind", "Unsupported"}, {"TypeName", "System.UInt32"}}},
	       {"tag", {{"Kind", "String"}, {"ElementKind", "Unsupported"}, {"TypeName", "System.String"}}},
	       {"static", {{"Kind", "Boolean"}, {"ElementKind", "Unsupported"}, {"TypeName", "System.Boolean"}}},
	       {"position", {{"Kind", "Vector3"}, {"ElementKind", "Unsupported"}, {"TypeName", "System.Numerics.Vector3"}}},
	       {"rotation",
	        {{"Kind", "Quaternion"}, {"ElementKind", "Unsupported"}, {"TypeName", "System.Numerics.Quaternion"}}},
	       {"scale",
	        {{"Kind", "Vector3"}, {"ElementKind", "Unsupported"}, {"TypeName", "System.Numerics.Vector3"}}}}}});
}

Result<SerializedJson> ApplyGameObjectProperties(const GameObject::Ptr& object, const SerializedJson& payload)
{
	if (!object || !payload.is_object() || !payload.contains("Fields") || !payload["Fields"].is_object())
	{
		return Result<SerializedJson>::Failure("Invalid prepared GameObject property payload");
	}
	try
	{
		const auto& fields = payload.at("Fields");
		if (!fields.at("name").is_string() || !fields.at("active").is_boolean() ||
		    !fields.at("layer").is_number_unsigned() || fields.at("layer").get<UInt32>() > 31 ||
		    !fields.at("tag").is_string() || fields.at("tag").get<std::string>().empty() ||
		    fields.at("tag").get<std::string>().size() > 256 || !fields.at("static").is_boolean() ||
		    !fields.at("position").is_array() || fields.at("position").size() != 3 ||
		    !fields.at("rotation").is_array() || fields.at("rotation").size() != 4 || !fields.at("scale").is_array() ||
		    fields.at("scale").size() != 3)
		{
			return Result<SerializedJson>::Failure("Prepared GameObject properties have an invalid shape");
		}
		LocalTransform transform;
		transform.position = {fields["position"][0].get<Float32>(), fields["position"][1].get<Float32>(),
		                      fields["position"][2].get<Float32>()};
		transform.rotation = {fields["rotation"][0].get<Float32>(), fields["rotation"][1].get<Float32>(),
		                      fields["rotation"][2].get<Float32>(), fields["rotation"][3].get<Float32>()};
		transform.scale = {fields["scale"][0].get<Float32>(), fields["scale"][1].get<Float32>(),
		                   fields["scale"][2].get<Float32>()};
		auto renamed = object->SetName(ToUrsaString(fields["name"].get<std::string>()));
		if (!renamed)
		{
			return Result<SerializedJson>::Failure(renamed.error);
		}
		auto activated = object->SetActive(fields["active"].get<bool>());
		if (!activated)
		{
			return Result<SerializedJson>::Failure(activated.error);
		}
		auto layered = object->SetLayer(fields["layer"].get<UInt32>());
		if (!layered)
		{
			return Result<SerializedJson>::Failure(layered.error);
		}
		auto tagged = object->SetTag(ToUrsaString(fields["tag"].get<std::string>()));
		if (!tagged)
		{
			return Result<SerializedJson>::Failure(tagged.error);
		}
		auto madeStatic = object->SetStatic(fields["static"].get<bool>());
		if (!madeStatic)
		{
			return Result<SerializedJson>::Failure(madeStatic.error);
		}
		auto transformed = object->SetLocalTransform(transform);
		if (!transformed)
		{
			return Result<SerializedJson>::Failure(transformed.error);
		}
		return CaptureGameObjectProperties(object);
	}
	catch (const std::exception& error)
	{
		return Result<SerializedJson>::Failure(ToUrsaString(error.what()));
	}
}

Result<std::unique_ptr<SerializedObject>> CreateGameObjectSerializedObject(GameObject::Ptr object)
{
	SerializedTargetAdapter adapter;
	adapter.capture = [object] { return CaptureGameObjectProperties(object); };
	adapter.apply = [object](const SerializedJson& candidate) { return ApplyGameObjectProperties(object, candidate); };
	adapter.prepare = [](const SerializedJson& original, const SerializedJson& candidate)
	{
		SerializedTargetCheckpoint checkpoint;
		checkpoint.serializedPayload = original;
		checkpoint.backendToken = {{"candidate", candidate}};
		return Result<SerializedTargetCheckpoint>::Success(std::move(checkpoint));
	};
	adapter.validate = [](const SerializedTargetCheckpoint& checkpoint)
	{
		const auto& fields = checkpoint.backendToken.at("candidate").at("Fields");
		return fields.at("name").get<std::string>().size() <= 256 && fields.at("layer").is_number_unsigned() &&
		               fields.at("layer").get<UInt32>() <= 31 && fields.at("tag").is_string() &&
		               !fields.at("tag").get<std::string>().empty() &&
		               fields.at("tag").get<std::string>().size() <= 256 && fields.at("static").is_boolean()
		           ? Result<void>{}
		           : Result<void>::Failure("GameObject name, tag, or layer is invalid");
	};
	adapter.publish = [object](const SerializedTargetCheckpoint& checkpoint)
	{ return ApplyGameObjectProperties(object, checkpoint.backendToken.at("candidate")); };
	adapter.restore = [object](const SerializedTargetCheckpoint& checkpoint)
	{
		return ApplyGameObjectProperties(object, checkpoint.serializedPayload)
		           ? Result<void>{}
		           : Result<void>::Failure("Cannot restore GameObject checkpoint");
	};
	return SerializedObject::Create(std::move(adapter));
}

Result<SerializedObjectGroup> CreateGameObjectGroup(const Vector<GameObject::Ptr>& objects,
                                                    const GameObject::Ptr& primary,
                                                    Vector<std::unique_ptr<SerializedObject>>& serializedTargets)
{
	Vector<SerializedObject*> targets;
	Size primaryIndex = 0;
	for (const auto& object : objects)
	{
		if (object == primary)
		{
			primaryIndex = targets.size();
		}
		auto target = CreateGameObjectSerializedObject(object);
		if (!target)
		{
			return Result<SerializedObjectGroup>::Failure(target.error);
		}
		targets.push_back(target.value.get());
		serializedTargets.push_back(std::move(target.value));
	}
	return SerializedObjectGroup::Create(std::move(targets), primaryIndex);
}

void CollectPrefabGameObjects(const GameObject::Ptr& root, const Vector<ResourceId>& selectedIds,
                              Vector<GameObject::Ptr>& objects)
{
	if (!root)
	{
		return;
	}
	if (std::find(selectedIds.begin(), selectedIds.end(), root->Id()) != selectedIds.end())
	{
		objects.push_back(root);
	}
	for (const auto& child : root->Children())
	{
		CollectPrefabGameObjects(child, selectedIds, objects);
	}
}

Result<Vector<GameObject::Ptr>> SelectedSceneObjects(Scene& scene, const GameObject::Ptr& primary,
                                                     const EditorSelectionContext* selection, ResourceId documentId)
{
	Vector<GameObject::Ptr> objects;
	if (!selection || selection->entries.size() < 2)
	{
		objects.push_back(primary);
		return Result<Vector<GameObject::Ptr>>::Success(std::move(objects));
	}
	for (const auto& entry : selection->entries)
	{
		if (entry.kind != EditorSelectionKind::GameObject || entry.documentId != documentId || entry.playSession ||
		    entry.IsMissing())
		{
			continue;
		}
		auto object = scene.GameObjectById(entry.objectId);
		if (!object)
		{
			continue;
		}
		objects.push_back(object.value);
	}
	if (objects.empty())
	{
		objects.push_back(primary);
	}
	return Result<Vector<GameObject::Ptr>>::Success(std::move(objects));
}

String GameObjectGroupEditKey(ResourceId documentId, const Vector<GameObject::Ptr>& targets)
{
	String key = documentId.ToString();
	for (const auto& target : targets)
	{
		if (target)
		{
			key += ":" + target->Id().ToString();
		}
	}
	return key;
}

Result<std::unique_ptr<SerializedObject>> CreateGameObjectSerializedProperties(GameObject::Ptr object)
{
	return CreateGameObjectSerializedObject(std::move(object));
}
} // namespace Ursa::Editor
