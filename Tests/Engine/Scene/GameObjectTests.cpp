#include <Core/Types.hpp>
#include <Scene/GameObject.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace
{
void Expect(bool condition, const char* message)
{
	if (!condition)
	{
		throw std::runtime_error(message);
	}
}

class TestComponent final : public Ursa::Component
{
public:
	explicit TestComponent(int& removalCount) : removed(removalCount)
	{
	}

	void OnRemove() override
	{
		++removed;
	}

private:
	int& removed;
};

void ExpectNear(Ursa::Float32 actual, Ursa::Float32 expected)
{
	if (std::abs(actual - expected) > 0.0001f)
	{
		throw std::runtime_error("GameObject world transform differs from expected value");
	}
}

void TestIdentityHierarchyAndTransform()
{
	auto root = Ursa::GameObject::Create("Root");
	auto child = Ursa::GameObject::Create("Child");
	auto sibling = Ursa::GameObject::Create("Sibling");
	Expect(root->IsValid() && child->IsValid() && root->Id() && child->Id() && root->Id() != child->Id(),
	       "GameObject identity was missing or reused");

	Ursa::LocalTransform rootTransform;
	rootTransform.position = {2.0f, 0.0f, 0.0f};
	Expect(static_cast<bool>(root->SetLocalTransform(rootTransform)), "Could not set the root transform");
	Ursa::LocalTransform childTransform;
	childTransform.position = {1.0f, 0.0f, 0.0f};
	Expect(static_cast<bool>(child->SetLocalTransform(childTransform)), "Could not set the child transform");
	Expect(static_cast<bool>(child->SetParent(root)), "Could not parent a GameObject");
	Expect(child->Parent() == root && root->Children().size() == 1 && root->Children().front() == child,
	       "GameObject hierarchy did not preserve parent and child references");
	ExpectNear(child->WorldTransform().value.At(0, 3), 3.0f);
	Expect(!root->SetParent(child), "GameObject hierarchy accepted a cycle");
	Expect(!child->SetParent(child), "GameObject hierarchy accepted self-parenting");
	Expect(child->Parent() == root, "Rejected reparenting changed the original hierarchy");
	Expect(static_cast<bool>(child->SetParent(sibling)), "Could not reparent a GameObject");
	Expect(root->Children().empty() && sibling->Children().front() == child && child->Parent() == sibling,
	       "Reparenting did not update both object lists");
	ExpectNear(child->WorldTransform().value.At(0, 3), 1.0f);
}

void TestWorldCacheInvalidation()
{
	auto root = Ursa::GameObject::Create("Root");
	auto middle = Ursa::GameObject::Create("Middle");
	auto leaf = Ursa::GameObject::Create("Leaf");
	Expect(middle->SetParent(root) && leaf->SetParent(middle), "Could not create transform chain");
	Ursa::LocalTransform local;
	local.position = {0, 0, 1};
	local.rotation = Ursa::Quat::FromAxisAngle({1, 0, 0}, 1.570796327f);
	Expect(static_cast<bool>(leaf->SetLocalTransform(local)), "Could not set leaf transform");
	ExpectNear(leaf->WorldTransform().value.At(2, 3), 1);
	ExpectNear(leaf->WorldRotation().value.x, 0.70710678f);

	Ursa::LocalTransform ancestor;
	ancestor.position = {10, 20, 30};
	ancestor.rotation = Ursa::Quat::FromAxisAngle({0, 1, 0}, 1.570796327f);
	ancestor.scale = {2, 0, 4};
	Expect(static_cast<bool>(root->SetLocalTransform(ancestor)), "Could not update cached ancestor");
	for (int pass = 0; pass < 2; ++pass)
	{
		const auto world = leaf->WorldTransform().value;
		ExpectNear(world.At(0, 3), 14);
		ExpectNear(world.At(2, 3), 30);
		const auto rotation = leaf->WorldRotation().value;
		ExpectNear(rotation.x, 0.5f);
		ExpectNear(rotation.y, 0.5f);
		ExpectNear(rotation.z, -0.5f);
		ExpectNear(rotation.w, 0.5f);
	}
	Expect(static_cast<bool>(leaf->SetWorldRotation({})), "World rotation should not need an invertible scale");
	ExpectNear(leaf->GetLocalTransform().value.rotation.y, -0.70710678f);
	ExpectNear(leaf->WorldRotation().value.w, 1);
	ExpectNear(leaf->WorldTransform().value.At(0, 3), 14);

	Expect(static_cast<bool>(middle->SetParent({})), "Could not detach warmed subtree");
	ExpectNear(leaf->WorldTransform().value.At(0, 3), 0);
	ExpectNear(leaf->WorldRotation().value.y, -0.70710678f);
	Expect(static_cast<bool>(middle->Destroy()), "Could not destroy cached subtree");
	Expect(!leaf->WorldTransform() && !leaf->WorldRotation() && !leaf->SetWorldRotation({}),
	       "Destroyed node exposed a cached transform");
}

void TestDetachedComponentsAndInvalidation()
{
	auto root = Ursa::GameObject::Create("Component owner");
	int removed = 0;
	auto added = root->AddComponent<TestComponent>(removed);
	Expect(static_cast<bool>(added), "Could not add a component to a detached GameObject");
	Expect(added.value->GetGameObject() == root, "Component did not report its owning GameObject");
	Expect(added.value->TryGetScene() == nullptr, "Detached component reported a Scene");
	bool rejectedSceneAccess = false;
	try
	{
		added.value->GetScene();
	}
	catch (const std::logic_error&)
	{
		rejectedSceneAccess = true;
	}
	Expect(rejectedSceneAccess, "Detached component allowed unsafe Scene access");
	Expect(root->FindComponent<TestComponent>() == added.value, "GameObject component lookup failed");
	Expect(root->FindComponents<TestComponent>().size() == 1, "GameObject multi-component lookup failed");
	Expect(static_cast<bool>(root->RemoveComponent(added.value)), "Could not remove a GameObject component");
	Expect(removed == 1 && root->FindComponent<TestComponent>() == nullptr,
	       "Removing a component did not clear it and invoke cleanup exactly once");

	auto child = Ursa::GameObject::Create("Child");
	Expect(static_cast<bool>(child->SetParent(root)), "Could not parent the child before destruction");
	Expect(static_cast<bool>(root->Destroy()), "Could not destroy a detached GameObject tree");
	Expect(!root->IsValid() && !child->IsValid(), "Destroyed GameObject handles remained valid");
	Expect(!root->Name() && !child->WorldTransform(), "Destroyed GameObject allowed access to stale data");
}
} // namespace

int RunGameObjectTests()
{
	try
	{
		TestIdentityHierarchyAndTransform();
		TestWorldCacheInvalidation();
		TestDetachedComponentsAndInvalidation();
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
