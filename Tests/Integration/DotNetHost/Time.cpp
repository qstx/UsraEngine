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
	Done(host.CloseScriptSession(session));
	Expect(resumed, "Managed clocks or delayed destruction did not resume");
}
} // namespace Ursa::Test
