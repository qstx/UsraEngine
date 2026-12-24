#include "TestSupport.hpp"
#include <Application/SceneFrameRunner.hpp>
#include <Scene/PhysicsComponents.hpp>
#include <Scripting/DotNet/ManagedScriptRuntime.hpp>
#include <Scripting/ManagedSceneApi.hpp>
#include <cmath>

namespace Ursa::Test
{
void TestManagedTime(DotNetHost& host, const VirtualPath& content)
{
	Scene scene;
	ManagedSceneApi api(scene);
	const auto session = Take(host.CreateScriptSession(false, &api));
	Done(host.LoadScriptContent(session, content));
	ManagedScriptRuntime runtime(scene, host, api, session);
	auto probe = Take(scene.CreateGameObject("Clock"));
	Take(runtime.CreateAndAdd(probe, "Ursa.SessionFixtures.TimeProbe, Ursa.SessionFixtures"));
	auto timer = Take(scene.CreateGameObject("Timer"));
	Done(scene.DestroyGameObject(timer, 0.05f));
	Take(probe->AddComponent<SphereColliderComponent>());
	Take(probe->AddComponent<RigidbodyComponent>());
	SceneFrameRunner runner;
	Done(runner.ConfigureFixedStep(0.02f));
	Done(runner.Tick(scene, 0.02f, nullptr, {}));
	const auto y = Take(probe->GetLocalTransform()).position.y;
	Expect(y < 0 && scene.TimeScale() == 0, "Script did not pause after first step");
	Done(runner.Tick(scene, 1, nullptr, {}));
	Expect(scene.Contains(timer) && Take(probe->GetLocalTransform()).position.y == y && Take(probe->Name()) == "Paused",
	       "Scaled timers or physics advanced while paused");
	Done(runner.Tick(scene, 0.04f, nullptr, {}));
	Expect(scene.Contains(timer) && Take(probe->Name()) == "Slow", "Incorrect half-speed clock or fixed backlog");
	Done(runner.Tick(scene, 0.02f, nullptr, {}));
	const bool resumed = Take(probe->Name()) == "Resumed" && !scene.Contains(timer);
	scene.Clear();
	runner.Reset();
	auto routine = Take(scene.CreateGameObject("Coroutine"));
	Take(runtime.CreateAndAdd(routine, "Ursa.SessionFixtures.CoroutineProbe, Ursa.SessionFixtures"));
	Done(runner.Tick(scene, 0.02f, nullptr, {}));
	Expect(Take(routine->Name()) == "Started", "First yield or explicit coroutine cancellation failed");
	Done(runner.Tick(scene, 0.02f, nullptr, {}));
	Done(runner.Tick(scene, 0.02f, nullptr, {}));
	Expect(Take(routine->Name()) == "Paused", "Paused clocks, nesting, predicates or self-cancellation failed");
	Done(runner.Tick(scene, 0.04f, nullptr, {}));
	Expect(Take(routine->Name()) == "Completed", "Fixed-step or scaled coroutine failed to resume");
	scene.Clear();

	auto addOwner = [&](const String& name)
	{
		auto owner = Take(scene.CreateGameObject(name));
		Take(runtime.CreateAndAdd(owner, "Ursa.SessionFixtures.CoroutineLifetimeProbe, Ursa.SessionFixtures"));
		return owner;
	};
	auto disabled = addOwner("Disabled");
	auto inactive = addOwner("Inactive");
	auto destroyed = addOwner("Destroy");
	auto expired = addOwner("Expired");
	Done(scene.DestroyGameObject(expired, 0.04f));
	Done(runner.Tick(scene, 0.02f, nullptr, {}));
	Done(inactive->SetActive(false));
	Done(runner.Tick(scene, 0.02f, nullptr, {}));
	Expect(!scene.Contains(destroyed) && !scene.Contains(expired) && Take(disabled->Name()) == "Continued",
	       "Destroy during coroutine or disabled script semantics failed");
	Done(inactive->SetActive(true));
	addOwner("Unload");
	Done(runner.Tick(scene, 0.02f, nullptr, {}));
	Scene replacement;
	Done(scene.ReplaceGraph(replacement));
	auto check = addOwner("Check");
	Done(runner.Tick(scene, 0.02f, nullptr, {}));
	Expect(Take(check->Name()) == "5/0", "Scene replacement or owner cancellation leaked coroutines");
	scene.Clear();
	Done(host.CloseScriptSession(session));
	Expect(resumed, "Managed clocks or delayed destruction did not resume");
}
} // namespace Ursa::Test
