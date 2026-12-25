#include <Application/SceneFrameRunner.hpp>
#include <Core/StringInterop.hpp>
#include <Scene/PhysicsComponents.hpp>
#include <Scene/CharacterControllerComponent.hpp>
#include <Scene/PhysicsContact.hpp>
#include <Scene/LayerMask.hpp>
#include <Serialization/PrefabAsset.hpp>
#include <Serialization/ComponentRegistry.hpp>
#include <Vfs/MemoryFileProvider.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace
{
using namespace Ursa;

template <class T> T Take(Result<T> result)
{
	if (!result)
	{
		throw std::runtime_error(ToStdString(result.error));
	}
	return std::move(result.value);
}

void Done(Result<void> result)
{
	if (!result)
	{
		throw std::runtime_error(ToStdString(result.error));
	}
}

void Expect(bool ok, const char* message)
{
	if (!ok)
	{
		throw std::runtime_error(message);
	}
}

GameObject::Ptr At(Scene& scene, Vec3 position)
{
	auto object = Take(scene.CreateGameObject());
	LocalTransform transform;
	transform.position = position;
	Done(object->SetLocalTransform(transform));
	return object;
}

BoxColliderComponent* Floor(Scene& scene)
{
	auto* floor = Take(At(scene, {0, -0.5f, 0})->AddComponent<BoxColliderComponent>());
	Done(floor->SetSize({20, 1, 20}));
	return floor;
}

Float32 Height(const GameObject::Ptr& object)
{
	return Take(object->WorldTransform()).At(1, 3);
}

void Tick(Scene& scene, SceneFrameRunner& runner, int frames, int hz = 60)
{
	for (int i = 0; i < frames; ++i)
	{
		Done(runner.Tick(scene, 1.f / hz, nullptr, {}));
	}
}

void TestLayerMask()
{
	constexpr LayerMask mask{LayerMask::FromLayer(0).value | LayerMask::FromLayer(31).value};
	static_assert(mask.value == 0x80000001u && mask.Contains(0) && mask.Contains(31) && !mask.Contains(32));
	static_assert(!LayerMask{}.Contains(0) && LayerMask{LayerMask::allLayers}.Contains(2));
	static_assert(LayerMask::defaultRaycastLayers == 0xfffffffbu &&
	              !LayerMask{LayerMask::defaultRaycastLayers}.Contains(2));
	Scene scene;
	auto object = At(scene, {});
	Done(object->SetLayer(31));
	Expect(!object->SetLayer(32) && mask.Contains(Take(object->Layer())), "Invalid layer changed the object");
}

Float32 Drop(int hz)
{
	Scene scene;
	SceneFrameRunner runner;
	auto* floor = Floor(scene);
	auto ball = At(scene, {0, 3, 0});
	auto* sphere = Take(ball->AddComponent<SphereColliderComponent>());
	auto* body = Take(ball->AddComponent<RigidbodyComponent>());
	auto box = At(scene, {3, 4, 0});
	Take(box->AddComponent<BoxColliderComponent>());
	Take(box->AddComponent<RigidbodyComponent>());
	Expect(!ball->AddComponent<BoxColliderComponent>() && !ball->AddComponent<RigidbodyComponent>(),
	       "Duplicate physics components accepted");
	Expect(!body->SetMass(0) && !sphere->SetRadius(-1) && !floor->SetSize({1, 0, 1}) &&
	           !body->SetLinearVelocity({NAN, 0, 0}),
	       "Invalid physics values accepted");
	Tick(scene, runner, hz / 2, hz);
	const auto falling = Height(ball);
	Expect(falling > 1.65f && falling < 1.8f && body->LinearVelocity().y < -4.8f, "Gravity timing");
	Gui::Session gui;
	Done(runner.TickGui(scene, 60, nullptr, {}, gui, {}, {320, 240}, false));
	Expect(Height(ball) == falling, "Pause advanced physics");
	Tick(scene, runner, hz * 2, hz);
	Expect(std::abs(Height(ball) - 0.5f) < 0.03f && std::abs(Height(box) - 0.5f) < 0.03f &&
	           std::abs(body->LinearVelocity().y) < 0.05f,
	       "Box or sphere failed to rest on the floor");
	Done(floor->SetEnabled(false));
	Tick(scene, runner, hz / 2, hz);
	Expect(Height(ball) < 0, "Disabled collider still blocked motion");
	return falling;
}

void TestLifetime()
{
	Scene scene;
	SceneFrameRunner runner;
	auto* floor = Floor(scene);
	auto parent = At(scene, {1, 2, 0});
	auto ball = Take(scene.CreateGameObject("Child", parent));
	Take(ball->AddComponent<SphereColliderComponent>());
	auto* body = Take(ball->AddComponent<RigidbodyComponent>());
	body->useGravity = false;
	Done(body->SetLinearVelocity({3, 0, 0}));
	Tick(scene, runner, 20);
	Expect(std::abs(Take(ball->WorldTransform()).At(0, 3) - 2.f) < 0.001f && Height(ball) == 2,
	       "Parent pose or velocity");
	Done(parent->SetActive(false));
	body->useGravity = true;
	Tick(scene, runner, 15);
	Expect(Height(ball) == 2, "Inactive ancestor did not suspend physics");
	Done(parent->SetActive(true));
	Tick(scene, runner, 90);
	Expect(std::abs(Height(ball) - 0.5f) < 0.03f, "Reactivation did not restore collision");
	Done(floor->GetGameObject()->Destroy());
	auto replacement = At(scene, {0, -10, 0});
	Take(replacement->AddComponent<BoxColliderComponent>());
	Tick(scene, runner, 30);
	Expect(Height(ball) < 0, "Destroyed body survived component slot reuse");
	Scene next;
	auto other = At(next, {0, 2, 0});
	Take(other->AddComponent<SphereColliderComponent>());
	Take(other->AddComponent<RigidbodyComponent>());
	Done(scene.ReplaceGraph(next));
	Tick(scene, runner, 120);
	Expect(Height(other) < -12, "Scene replacement retained physics bodies");
}

void TestReconfiguration()
{
	Scene scene;
	SceneFrameRunner runner;
	Floor(scene);
	auto ball = At(scene, {0, 3, 0});
	auto* sphere = Take(ball->AddComponent<SphereColliderComponent>());
	auto* body = Take(ball->AddComponent<RigidbodyComponent>());
	Done(body->SetEnabled(false));
	Tick(scene, runner, 5);
	Expect(Height(ball) == 3, "Disabled rigidbody moved");
	Done(body->SetEnabled(true));
	Tick(scene, runner, 100);
	Done(sphere->SetRadius(0.25f));
	Tick(scene, runner, 60);
	Expect(std::abs(Height(ball) - 0.25f) < 0.03f, "Changed radius did not update the collision shape");
	LocalTransform pose;
	pose.position.y = 2;
	pose.scale = {1, 2, 3};
	Done(ball->SetLocalTransform(pose));
	Tick(scene, runner, 100);
	Expect(std::abs(Height(ball) - 0.75f) < 0.03f, "Sphere ignored its largest scale axis");
	FrameContext invalid;
	invalid.fixedDeltaSeconds = NAN;
	Expect(!scene.FixedUpdate(invalid), "Invalid physics step accepted");
}

void TestRaycast()
{
	Scene scene;
	const Vec3 origin{0, 5, 0};
	const Vec3 down{0, -3, 0};
	Expect(!Take(scene.Raycast(origin, down)).collider, "Empty scene raycast");
	auto* ground = Floor(scene);
	const auto floorId = ground->Id();
	auto parent = At(scene, {0, 2, 0});
	auto ball = Take(scene.CreateGameObject("Target", parent));
	auto* sphere = Take(ball->AddComponent<SphereColliderComponent>());
	auto* body = Take(ball->AddComponent<RigidbodyComponent>());
	Done(ball->SetLayer(2));
	auto hit = Take(scene.Raycast(origin, down));
	Expect(hit.collider == floorId && !hit.rigidbody && std::abs(hit.distance - 5) < 1.e-4f &&
	           std::abs(hit.point.y) < 1.e-4f && hit.normal.y > 0.999f,
	       "Default ray must skip layer 2 and hit the static floor");
	hit = Take(scene.Raycast(origin, down, 2.5f, {LayerMask::allLayers}));
	Expect(hit.collider == sphere->Id() && hit.rigidbody == body->Id() && std::abs(hit.distance - 2.5f) < 1.e-4f &&
	           std::abs(hit.point.y - 2.5f) < 1.e-4f && hit.normal.y > 0.999f && Height(ball) == 2,
	       "Endpoint, dynamic identity, normal or distance");
	Done(ball->SetLayer(31));
	Expect(Take(scene.Raycast(origin, down)).collider == sphere->Id() &&
	           Take(scene.Raycast(origin, down, 5, LayerMask::FromLayer(0))).collider == floorId &&
	           Take(scene.Raycast({0, 2, 0}, down)).collider == floorId,
	       "Nearest after changing layers or ray from inside sphere");
	Expect(!Take(scene.Raycast(origin, down, 2.49f)).collider && !Take(scene.Raycast(origin, {}, 10)).collider &&
	           !Take(scene.Raycast(origin, down, 0)).collider && !Take(scene.Raycast(origin, down, NAN)).collider &&
	           !Take(scene.Raycast(origin, down, 10, {})).collider &&
	           !Take(scene.Raycast({NAN, 0, 0}, down)).collider && !Take(scene.Raycast({0, -0.5f, 0}, down)).collider,
	       "Invalid or excluded ray hit");
	const auto target = [&] { return Take(scene.Raycast(origin, down, 10, LayerMask::FromLayer(31))).collider; };
	Done(parent->SetActive(false));
	Expect(!target(), "Inactive ancestor hit");
	Done(parent->SetActive(true));
	Done(body->SetEnabled(false));
	Expect(!target(), "Disabled body hit");
	Done(body->SetEnabled(true));
	Done(sphere->SetEnabled(false));
	Expect(!target(), "Disabled sphere hit");
	Done(sphere->SetEnabled(true));
	Done(sphere->SetRadius(1));
	Expect(std::abs(Take(scene.Raycast(origin, down)).distance - 2) < 1.e-4f, "Updated radius ignored");
	auto pose = Take(ball->GetLocalTransform());
	pose.scale = {1, 1, 2};
	Done(ball->SetLocalTransform(pose));
	Expect(std::abs(Take(scene.Raycast(origin, down)).distance - 1) < 1.e-4f, "Ray ignored maximum sphere scale");
	pose.scale.x = 0;
	Done(ball->SetLocalTransform(pose));
	Expect(!target(), "Zero scale collider hit");
	pose.scale = {1, 1, 1};
	pose.position.x = 4;
	Done(ball->SetLocalTransform(pose));
	Expect(!target(), "Moved sphere still hit");
	const auto old = sphere->Id();
	Done(ball->Destroy());
	Expect(!Take(scene.Raycast({4, 5, 0}, down, 10, LayerMask::FromLayer(31))).collider, "Destroyed sphere still hit");
	auto* box = Take(At(scene, {0, 2, 0})->AddComponent<BoxColliderComponent>());
	pose = {};
	pose.position.y = 2;
	pose.rotation = Quat::FromAxisAngle({0, 0, 1}, 0.78539816f);
	pose.scale = {1, 4, 1};
	Done(box->GetGameObject()->SetLocalTransform(pose));
	hit = Take(scene.Raycast(origin, down));
	Expect(hit.collider == box->Id() && hit.collider != old && !hit.rigidbody && !target() &&
	           std::abs(hit.distance - (3 - std::sqrt(0.5f))) < 1.e-4f &&
	           std::abs(hit.normal.x - std::sqrt(0.5f)) < 1.e-4f && std::abs(hit.normal.y - std::sqrt(0.5f)) < 1.e-4f,
	       "Replaced collider, oriented box scale or world normal");
	Scene next;
	Done(scene.ReplaceGraph(next));
	Expect(!Take(scene.Raycast(origin, down)).collider, "Ray hit previous scene");
}

struct ContactProbe final : Component
{
	Vector<PhysicsContact> events;
	bool destroyOther = false;

	Result<void> OnPhysicsContact(const FrameContext&, const PhysicsContact& contact) override
	{
		events.push_back(contact);
		if (destroyOther && contact.phase == ContactPhase::Enter)
		{
			return GetScene().GetComponent(contact.other)->GetGameObject()->Destroy();
		}
		return {};
	}
};

void TestCollisions()
{
	Scene scene;
	SceneFrameRunner runner;
	auto* floor = Floor(scene);
	auto* ground = Take(floor->GetGameObject()->AddComponent<ContactProbe>());
	auto ball = At(scene, {0, 0.49f, 0});
	auto* sphere = Take(ball->AddComponent<SphereColliderComponent>());
	auto* body = Take(ball->AddComponent<RigidbodyComponent>());
	auto* probe = Take(ball->AddComponent<ContactProbe>());
	Done(body->SetLinearVelocity({0, -1, 0}));
	Tick(scene, runner, 1);
	Expect(probe->events.size() == 1 && ground->events.size() == 1, "Expected one contact on both objects");
	const auto first = probe->events.front();
	const auto reverse = ground->events.front();
	Expect(first.phase == ContactPhase::Enter && first.other == floor->Id() && !first.otherRigidbody &&
	           reverse.other == sphere->Id() && reverse.otherRigidbody == body->Id() && first.normal.y > 0.99f &&
	           reverse.normal.y < -0.99f && std::abs(first.point.y) < 0.02f && first.relativeVelocity.y < 0 &&
	           reverse.relativeVelocity.y > 0,
	       "Incorrect contact identity, normal or relative velocity");
	Take(scene.Raycast({0, 2, 0}, {0, -1, 0}));
	Expect(probe->events.size() == 1, "Raycast dispatched contacts");
	Tick(scene, runner, 1, 30);
	Expect(probe->events.size() == 3 && probe->events[1].phase == ContactPhase::Stay &&
	           probe->events[2].phase == ContactPhase::Stay,
	       "Stay must run once per fixed step");
	Done(sphere->SetEnabled(false));
	Tick(scene, runner, 2);
	Expect(ground->events.size() == 4 && ground->events.back().phase == ContactPhase::Exit && probe->events.size() == 3,
	       "Disabled collider exit count");
	Done(sphere->SetEnabled(true));
	Tick(scene, runner, 1);
	Expect(ground->events.back().phase == ContactPhase::Enter, "Re-enabled pair did not enter");
	const auto old = sphere->Id();
	Done(ball->Destroy());
	auto replacement = At(scene, {0, 0.49f, 0});
	auto* box = Take(replacement->AddComponent<BoxColliderComponent>());
	const auto next = box->Id();
	Take(replacement->AddComponent<RigidbodyComponent>());
	ground->destroyOther = true;
	Tick(scene, runner, 2);
	Expect(!scene.Contains(replacement) && ground->events.size() == 8 &&
	           ground->events[5].phase == ContactPhase::Exit && ground->events[5].other == old &&
	           ground->events[6].phase == ContactPhase::Enter && ground->events[6].other == next &&
	           ground->events[7].phase == ContactPhase::Exit && ground->events[7].other == next,
	       "Replacement or destruction during callback left stale contacts");
}

void TestTriggers()
{
	Scene scene;
	SceneFrameRunner runner;
	auto* gate = Floor(scene);
	gate->isTrigger = true;
	auto* sensor = Take(gate->GetGameObject()->AddComponent<ContactProbe>());
	auto ball = At(scene, {0, 1, 0});
	auto* sphere = Take(ball->AddComponent<SphereColliderComponent>());
	auto* body = Take(ball->AddComponent<RigidbodyComponent>());
	body->useGravity = false;
	Done(body->SetLinearVelocity({0, -3, 0}));
	auto* probe = Take(ball->AddComponent<ContactProbe>());
	Tick(scene, runner, 60);
	Expect(std::abs(Height(ball) + 2) < 1.e-4f && body->LinearVelocity().y == -3,
	       "Trigger blocked motion or changed velocity");
	Expect(probe->events.size() > 3 && sensor->events.size() == probe->events.size(), "Missing trigger callbacks");
	for (Size i = 0; i < probe->events.size(); ++i)
	{
		const auto phase = i == 0                          ? ContactPhase::Enter
		                   : i + 1 == probe->events.size() ? ContactPhase::Exit
		                                                   : ContactPhase::Stay;
		const auto& a = probe->events[i];
		const auto& b = sensor->events[i];
		Expect(a.trigger && b.trigger && a.phase == phase && b.phase == phase && a.other == gate->Id() &&
		           b.other == sphere->Id(),
		       "Trigger sequence or identity");
	}
	Expect(Take(scene.Raycast({0, 1, 0}, {0, -1, 0})).collider == gate->Id(), "Trigger not queryable");

	LocalTransform pose;
	pose.position.y = 0.49f;
	Done(ball->SetLocalTransform(pose));
	Done(body->SetLinearVelocity({}));
	probe->events.clear();
	Tick(scene, runner, 1);
	gate->isTrigger = false;
	Tick(scene, runner, 1);
	sphere->isTrigger = true;
	Tick(scene, runner, 1);
	Expect(probe->events.size() == 5 && probe->events[1].trigger && probe->events[1].phase == ContactPhase::Exit &&
	           !probe->events[2].trigger && probe->events[2].phase == ContactPhase::Enter &&
	           !probe->events[3].trigger && probe->events[3].phase == ContactPhase::Exit && probe->events[4].trigger &&
	           probe->events[4].phase == ContactPhase::Enter,
	       "Mode change did not exit before enter");
	Done(gate->SetEnabled(false));
	Tick(scene, runner, 2);
	Expect(probe->events.size() == 6 && probe->events.back().trigger &&
	           probe->events.back().phase == ContactPhase::Exit,
	       "Disabled overlap did not exit exactly once");
	Done(gate->SetEnabled(true));
	Tick(scene, runner, 1);
	Expect(probe->events.back().phase == ContactPhase::Enter, "Re-enabled trigger did not enter");
	Scene next;
	auto* fresh = Take(Floor(next)->GetGameObject()->AddComponent<ContactProbe>());
	Done(scene.ReplaceGraph(next));
	Tick(scene, runner, 2);
	Expect(fresh->events.empty(), "Replaced scene leaked trigger events");
}

struct WalkProbe final : Component
{
	int steps = 0;

	Result<void> FixedUpdate(const FrameContext& context) override
	{
		++steps;
		const auto result = GetGameObject()->FindComponent<CharacterControllerComponent>()->Move(
		    {3 * context.fixedDeltaSeconds, -0.01f, 2 * context.fixedDeltaSeconds});
		return result ? Result<void>{} : Result<void>::Failure(result.error);
	}
};

Vec3 Walk(int hz)
{
	Scene scene;
	SceneFrameRunner runner;
	Floor(scene);
	auto* wall = Take(At(scene, {2, 1, 0})->AddComponent<BoxColliderComponent>());
	Done(wall->SetSize({0.2f, 4, 12}));
	auto* gate = Take(At(scene, {0.8f, 1, 0})->AddComponent<BoxColliderComponent>());
	gate->isTrigger = true;
	auto player = At(scene, {0, 2, 0});
	auto* controller = Take(player->AddComponent<CharacterControllerComponent>());
	Expect(!player->AddComponent<RigidbodyComponent>() && !player->AddComponent<CharacterControllerComponent>(),
	       "Conflicting motion components");
	Expect(!controller->SetSettings({1, 1, 0, 40}) && !controller->SetSettings({2, 0.5f, -1, 40}) &&
	           !controller->SetSettings({2, 0.5f, 0, 90}) && !controller->Move({0, NAN, 0}),
	       "Invalid character input accepted");
	Expect(!controller->IsGrounded(), "New controller retained ground state");
	const auto land = Take(controller->Move({0, -4, 0}));
	Expect((land & CharacterControllerComponent::below) && controller->IsGrounded() && std::abs(Height(player)) < 0.03f,
	       "Capsule did not land");
	auto* walk = Take(player->AddComponent<WalkProbe>());
	Tick(scene, runner, hz, hz);
	auto position = Take(player->GetLocalTransform()).position;
	Expect(walk->steps == 60 && controller->IsGrounded() && std::abs(position.x - 1.5f) < 0.05f &&
	           std::abs(position.z - 2) < 0.03f,
	       "Character did not slide along the wall");
	Expect((Take(controller->Move({1, 0, 0})) & CharacterControllerComponent::sides) != 0, "Missing side flag");
	auto* roof = Take(At(scene, {1, 2.25f, 2})->AddComponent<BoxColliderComponent>());
	Done(roof->SetSize({3, 0.1f, 4}));
	Expect((Take(controller->Move({0, 2, 0})) & CharacterControllerComponent::above) && !controller->IsGrounded() &&
	           Height(player) < 0.45f,
	       "Missing ceiling flag or stale ground");
	Done(controller->SetEnabled(false));
	Expect(!controller->Move({1, 0, 0}), "Disabled controller moved");
	return position;
}

void TestCharacterLifetime()
{
	Scene scene;
	Floor(scene);
	auto parent = At(scene, {});
	LocalTransform pose;
	pose.position = {1, 2, 3};
	pose.rotation = Quat::FromAxisAngle({0, 1, 0}, 0.5f);
	pose.scale = {2, 1, 3};
	Done(parent->SetLocalTransform(pose));
	auto player = Take(scene.CreateGameObject("Child", parent));
	auto* controller = Take(player->AddComponent<CharacterControllerComponent>());
	Take(player->AddComponent<SphereColliderComponent>());
	Take(controller->Move({1, -4, 0}));
	const auto world = Take(player->WorldTransform());
	Expect(controller->IsGrounded() && std::abs(world.At(0, 3) - 2) < 0.01f && std::abs(world.At(1, 3)) < 0.03f &&
	           std::abs(world.At(2, 3) - 3) < 0.01f,
	       "Parent transform or self collision corrupted character motion");
	Scene next;
	auto target = At(next, {});
	auto* fresh = Take(target->AddComponent<CharacterControllerComponent>());
	Done(scene.ReplaceGraph(next));
	Expect(!fresh->IsGrounded() && Take(fresh->Move({0, -1, 0})) == 0 && Height(target) == -1,
	       "Replaced scene retained character support");
}

void TestStairsAndSlope()
{
	for (float height : {0.2f, 0.75f})
	{
		Scene scene;
		Floor(scene);
		auto* step = Take(At(scene, {3, height / 2, 0})->AddComponent<BoxColliderComponent>());
		Done(step->SetSize({4, height, 3}));
		auto player = At(scene, {});
		auto* controller = Take(player->AddComponent<CharacterControllerComponent>());
		for (int i = 0; i < 50; ++i)
		{
			Take(controller->Move({0.04f, -0.005f, 0}));
		}
		const auto position = Take(player->GetLocalTransform()).position;
		Expect(height < 0.3f ? position.x > 1.8f && std::abs(position.y - height) < 0.03f : position.x < 1.f,
		       "Character failed step height test");
	}
	for (float slope : {25.f, 65.f})
	{
		Scene scene;
		const float angle = slope * 0.01745329252f;
		auto ramp = At(scene, {});
		LocalTransform pose;
		pose.rotation = Quat::FromAxisAngle({0, 0, 1}, angle);
		pose.position = {3 * std::cos(angle) + 0.1f * std::sin(angle), 3 * std::sin(angle) - 0.1f * std::cos(angle), 0};
		Done(ramp->SetLocalTransform(pose));
		Done(Take(ramp->AddComponent<BoxColliderComponent>())->SetSize({6, 0.2f, 4}));
		Floor(scene);
		auto player = At(scene, {-1, 0, 0});
		auto* controller = Take(player->AddComponent<CharacterControllerComponent>());
		for (int i = 0; i < 75; ++i)
		{
			Take(controller->Move({0.04f, -0.005f, 0}));
		}
		const auto top = Take(player->GetLocalTransform()).position;
		if (slope > 45)
		{
			Expect(top.x < 0.1f && top.y < 0.1f, "Character climbed a steep slope");
			continue;
		}
		Expect(top.x > 1 && top.y > 0.5f && controller->IsGrounded(), "Character could not climb a walkable slope");
		for (int i = 0; i < 75; ++i)
		{
			Take(controller->Move({-0.04f, 0, 0}));
		}
		Expect(std::abs(Height(player)) < 0.03f && controller->IsGrounded(), "Character lost ground on descent");
	}
}

void TestPrefab()
{
	VirtualFileSystem files;
	Done(files.MountProvider("prj", std::make_shared<MemoryFileProvider>(), MountAccess::ReadWrite));
	auto resources = Take(ResourceSession::Open(files));
	ComponentRegistry codecs;
	Done(RegisterBuiltinComponents(codecs));
	auto root = GameObject::Create("Projectile");
	auto* body = Take(root->AddComponent<RigidbodyComponent>());
	Done(body->SetMass(2));
	body->useGravity = false;
	Done(body->SetLinearVelocity({3, 4, 5}));
	auto* sphere = Take(root->AddComponent<SphereColliderComponent>());
	sphere->isTrigger = true;
	Done(sphere->SetRadius(0.25f));
	auto child = GameObject::Create("Box");
	Done(child->SetParent(root));
	auto* box = Take(child->AddComponent<BoxColliderComponent>());
	box->isTrigger = true;
	Done(box->SetSize({2, 3, 4}));
	auto* controller = Take(child->AddComponent<CharacterControllerComponent>());
	Done(controller->SetSettings({2.2f, 0.5f, 0.25f, 35}));
	PrefabAsset prefab(ResourceId::Generate(), root);
	Scene scene;
	ComponentLoadContext context(*resources);
	const auto clone = Take(prefab.Instantiate(scene, codecs, context));
	auto* copiedController = clone->Children()[0]->FindComponent<CharacterControllerComponent>();
	Expect(copiedController && copiedController->Settings().slopeLimit == 35 &&
	           copiedController->Settings().height == 2.2f && !copiedController->IsGrounded(),
	       "Controller prefab state");
	auto* copy = clone->FindComponent<RigidbodyComponent>();
	Expect(copy && copy->Mass() == 2 && !copy->useGravity && copy->LinearVelocity().x == 0 &&
	           clone->FindComponent<SphereColliderComponent>()->Radius() == 0.25f &&
	           clone->FindComponent<SphereColliderComponent>()->isTrigger &&
	           clone->Children()[0]->FindComponent<BoxColliderComponent>()->isTrigger &&
	           clone->Children()[0]->FindComponent<BoxColliderComponent>()->Size().z == 4,
	       "Physics prefab state");
}
} // namespace

int RunPhysicsTests()
{
	try
	{
		const auto low = Drop(30);
		const auto high = Drop(120);
		Expect(std::abs(low - high) < 0.0001f, "Simulation depends on render rate");
		TestLayerMask();
		TestLifetime();
		TestReconfiguration();
		TestRaycast();
		TestCollisions();
		TestTriggers();
		const auto slow = Walk(30);
		const auto fast = Walk(120);
		Expect(Dot(slow - fast, slow - fast) < 1.e-8f, "Character displacement depends on render rate");
		TestStairsAndSlope();
		TestCharacterLifetime();
		TestPrefab();
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
