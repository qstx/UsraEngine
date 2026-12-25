#include <Inspector/SceneInspectorPrefabOverrides.hpp>

#include <Assets/SceneDraft.hpp>
#include <optional>
#include <utility>

namespace Ursa::Editor
{
using GroupCommitObserver = SceneInspectorGroupCommitObserver;

namespace
{
struct PrefabOverrideTarget
{
	ResourceId instanceId;
	ResourceId sourceObjectId;
};

Result<std::optional<PrefabOverrideTarget>>
FindPrefabOverrideTarget(SceneDraft* draft, Scene* scene, const GameObject::Ptr& owner, const Component* component)
{
	if (!draft || !scene || !draft->Linked() || !draft->LinkedScene())
	{
		return Result<std::optional<PrefabOverrideTarget>>::Success(std::nullopt);
	}
	Result<ResourceId> sceneId = component ? scene->ComponentPersistentId(component->Id()) : scene->PersistentId(owner);
	if (!sceneId)
	{
		return Result<std::optional<PrefabOverrideTarget>>::Failure(sceneId.error);
	}
	const String sceneIdText = sceneId.value.ToString();
	for (const auto& instance : draft->LinkedScene()->scopedIds)
	{
		for (const auto& mapping : instance.second)
		{
			if (mapping.second != sceneIdText)
			{
				continue;
			}
			auto instanceId = ResourceId::Parse(instance.first);
			auto sourceId = ResourceId::Parse(mapping.first);
			if (!instanceId || !sourceId)
			{
				return Result<std::optional<PrefabOverrideTarget>>::Failure(!instanceId ? instanceId.error
				                                                                        : sourceId.error);
			}
			return Result<std::optional<PrefabOverrideTarget>>::Success(
			    PrefabOverrideTarget{instanceId.value, sourceId.value});
		}
	}
	return Result<std::optional<PrefabOverrideTarget>>::Success(std::nullopt);
}
} // namespace

Result<SceneInspectorGroupCommitObserver> MakePrefabOverrideCommit(SceneDraft* draft, Scene* scene,
                                                                   const Vector<GameObject::Ptr>& objects,
                                                                   const Vector<Component*>* components)
{
	if (!draft || !scene || !draft->Linked() || !draft->LinkedScene())
	{
		return Result<GroupCommitObserver>::Success({});
	}
	Vector<std::optional<PrefabOverrideTarget>> targets;
	if (components)
	{
		for (Component* component : *components)
		{
			auto target = FindPrefabOverrideTarget(draft, scene, component->GetGameObject(), component);
			if (!target)
			{
				return Result<GroupCommitObserver>::Failure(target.error);
			}
			targets.push_back(std::move(target.value));
		}
	}
	else
	{
		for (const auto& object : objects)
		{
			auto target = FindPrefabOverrideTarget(draft, scene, object, nullptr);
			if (!target)
			{
				return Result<GroupCommitObserver>::Failure(target.error);
			}
			targets.push_back(std::move(target.value));
		}
	}
	return Result<GroupCommitObserver>::Success(
	    [draft, targets = std::move(targets),
	     isComponent = components != nullptr](const SerializedObjectGroup& group, const String& editedPath,
	                                          const Vector<bool>& changedTargets) -> Result<void>
	    {
		    if (targets.size() != group.TargetCount() || changedTargets.size() != group.TargetCount())
		    {
			    return Result<void>::Failure("Prefab override target mapping no longer matches the selection");
		    }
		    String rootPath = editedPath;
		    const Size separator = rootPath.find('/', String("/Fields/").size());
		    if (separator != String::npos)
		    {
			    rootPath.resize(separator);
		    }
		    if (rootPath.rfind("/Fields/", 0) != 0)
		    {
			    return Result<void>::Failure("Cannot map edited property to a Prefab serialized field");
		    }
		    const String field = rootPath.substr(String("/Fields/").size());
		    String overridePath;
		    const bool worldTransformEdit = field == "worldTransform";
		    if (isComponent)
		    {
			    overridePath = "/data/" + field;
		    }
		    else if (field == "name")
		    {
			    overridePath = "/name";
		    }
		    else if (field == "active")
		    {
			    overridePath = "/enabled";
		    }
		    else if (field == "layer")
		    {
			    overridePath = "/layer";
		    }
		    else if (field == "tag")
		    {
			    overridePath = "/tag";
		    }
		    else if (field == "static")
		    {
			    overridePath = "/static";
		    }
		    else if (field == "position" || field == "rotation" || field == "scale")
		    {
			    overridePath = "/localTransform/" + field;
		    }
		    else if (!worldTransformEdit)
		    {
			    return Result<void>::Failure("Unsupported Prefab override field " + field);
		    }
		    Vector<SceneInstancePropertyOverride> overrides;
		    for (Size index = 0; index < targets.size(); ++index)
		    {
			    if (!targets[index] || !changedTargets[index])
			    {
				    continue;
			    }
			    if (worldTransformEdit)
			    {
				    for (const auto& item :
				         {std::pair<const char*, const char*>{"/Fields/position", "/localTransform/position"},
				          {"/Fields/rotation", "/localTransform/rotation"},
				          {"/Fields/scale", "/localTransform/scale"}})
				    {
					    auto value = group.TargetValue(index, item.first);
					    if (!value)
					    {
						    return Result<void>::Failure(value.error);
					    }
					    overrides.push_back({targets[index]->instanceId, targets[index]->sourceObjectId, item.second,
					                         std::move(value.value)});
				    }
			    }
			    else
			    {
				    auto value = group.TargetValue(index, rootPath);
				    if (!value)
				    {
					    return Result<void>::Failure(value.error);
				    }
				    overrides.push_back({targets[index]->instanceId, targets[index]->sourceObjectId, overridePath,
				                         std::move(value.value)});
			    }
		    }
		    return draft->SetInstanceProperties(overrides);
	    });
}
} // namespace Ursa::Editor
