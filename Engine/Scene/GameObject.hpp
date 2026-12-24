#pragma once
#include <Core/Types.hpp>
#include <Core/Containers.hpp>
#include <Core/Result.hpp>
#include <Math/Mat4.hpp>
#include <Scene/Component.hpp>
#include <Scene/LocalTransform.hpp>
#include <Serialization/ResourceId.hpp>
#include <memory>
#include <limits>
#include <type_traits>
#include <utility>

namespace Ursa
{
namespace Rendering
{
class RenderScene;
}

class GameObject final : public Serializable, public std::enable_shared_from_this<GameObject>
{
public:
	using Ptr = std::shared_ptr<GameObject>;

	String SerializationType() const override
	{
		return "ursa.GameObject";
	}

	Result<void> Serialize(ArchiveWriter& writer) const override;

	Result<void> Deserialize(const ArchiveReader& reader, SerializationContext& context) override;

	static Ptr Create(String objectName = {});

	~GameObject();

	GameObject(const GameObject&) = delete;

	GameObject& operator=(const GameObject&) = delete;

	ResourceId Id() const
	{
		return id;
	}

	Result<void> SetId(ResourceId value);

	bool IsValid() const
	{
		return alive;
	}

	bool IsAssetTemplate() const
	{
		return static_cast<bool>(assetTemplate);
	}

	void SetAssetTemplate(ResourceId value);

	Result<void> ValidateComponent(const Component& component) const;

	Scene* TryGetScene() const
	{
		return scene;
	}

	Result<String> Name() const;

	Result<void> SetName(String value);

	Result<String> Tag() const;

	Result<void> SetTag(String value);

	Result<bool> IsStatic() const;

	Result<void> SetStatic(bool value);

	Result<UInt32> Layer() const;

	Result<void> SetLayer(UInt32 value);

	Result<void> SetParent(Ptr newParent);

	Ptr Parent() const;

	Vector<Ptr> Children() const
	{
		return children;
	}

	Result<void> Destroy();

	Result<void> SetLocalTransform(LocalTransform value);

	Result<LocalTransform> GetLocalTransform() const;

	Result<Mat4> WorldTransform() const;

	Result<Quat> WorldRotation() const;

	Result<void> SetWorldRotation(Quat value);

	Result<void> SetActive(bool value);

	Result<bool> ActiveSelf() const;

	Result<bool> ActiveInHierarchy() const;

	template <class T, class... Args> Result<T*> AddComponent(Args&&... args)
	{
		static_assert(std::is_base_of<Component, T>::value, "GameObject components must derive from Component");
		auto added = AddComponentOwned(std::make_unique<T>(std::forward<Args>(args)...));
		if (!added)
		{
			return Result<T*>::Failure(added.error);
		}
		return Result<T*>::Success(static_cast<T*>(added.value));
	}

	template <class T> T* FindComponent() const
	{
		for (const auto& component : components)
		{
			if (!ComponentAvailable(*component))
			{
				continue;
			}
			if (auto* typed = dynamic_cast<T*>(component.get()))
			{
				return typed;
			}
		}
		return nullptr;
	}

	template <class T> Vector<T*> FindComponents() const
	{
		Vector<T*> found;
		for (const auto& component : components)
		{
			if (!ComponentAvailable(*component))
			{
				continue;
			}
			if (auto* typed = dynamic_cast<T*>(component.get()))
			{
				found.push_back(typed);
			}
		}
		return found;
	}

	Result<void> RemoveComponent(Component* component);
	Result<void> ReorderDetachedComponent(Component* component, Ursa::Size index);

	// Transfers a component out of a detached staging object without invoking removal callbacks.
	Result<std::unique_ptr<Component>> ReleaseDetachedComponent(Component* component);
	Result<Component*> AdoptDetachedComponent(std::unique_ptr<Component> component);

	Vector<Component*> Components() const;

private:
	bool ComponentAvailable(const Component& component) const;

	friend class Scene;
	friend class PrefabAsset;
	friend class Rendering::RenderScene;

	explicit GameObject(String objectName);

	Result<Component*> AddComponentOwned(std::unique_ptr<Component> component);

	Result<void> RemoveComponentOwned(Component* component);

	Result<void> SetParentInternal(GameObject* newParent);

	void InvalidateWorldTransform();

	void DestroyDetachedTree();

	Result<void> RequireDetached(const char* operation) const;

	ResourceId id;
	ResourceId assetTemplate;
	String name;
	String tag = "Untagged";
	GameObject* parent = nullptr;
	Vector<Ptr> children;
	Vector<std::unique_ptr<Component>> components;
	LocalTransform localTransform;
	mutable Mat4 cachedWorldTransform;
	mutable Quat cachedWorldRotation;
	mutable bool worldTransformDirty = true;
	mutable bool worldRotationDirty = true;
	bool activeSelf = true;
	UInt32 layer = 0;
	bool isStatic = false;
	bool alive = true;
	Scene* scene = nullptr;
	Ursa::UInt32 sceneNodeIndex = std::numeric_limits<Ursa::UInt32>::max();
	Ursa::UInt32 sceneNodeGeneration = 0;
};
} // namespace Ursa
