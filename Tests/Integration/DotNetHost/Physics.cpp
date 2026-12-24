#include "TestSupport.hpp"
#include <Application/SceneFrameRunner.hpp>
#include <Scripting/DotNet/ManagedScriptRuntime.hpp>
#include <Scripting/ManagedSceneApi.hpp>
#include <cmath>

namespace Ursa::Test
{
void TestManagedPhysics(DotNetHost& host, const VirtualPath& content)
{
	Scene scene;
	ManagedSceneApi api(scene);
	const auto session = Take(host.CreateScriptSession(false, &api));
	Done(host.LoadScriptContent(session, content));
	ManagedScriptRuntime runtime(scene, host, api, session);
	auto ball = Take(scene.CreateGameObject("Probe"));
	Take(runtime.CreateAndAdd(ball, "Ursa.SessionFixtures.PhysicsProbe, Ursa.SessionFixtures"));
	SceneFrameRunner runner;
	Done(runner.Tick(scene, 1.f / 60, nullptr, {}));
	const bool observed =
	    Take(ball->Name()) == "Falling" && std::abs(Take(ball->GetLocalTransform()).position.x - 1.f / 60) < 0.0001f;
	for (int i = 0; i < 120; ++i)
	{
		Done(runner.Tick(scene, 1.f / 60, nullptr, {}));
	}
	const auto height = Take(ball->GetLocalTransform()).position.y;
	scene.Clear();
	Done(host.CloseScriptSession(session));
	Expect(observed, "C# FixedUpdate velocity did not reach the same step or Update missed the resulting pose");
	Expect(std::abs(height - 0.25f) < 0.03f, "C# sphere did not land on the box at the configured radius");
}
} // namespace Ursa::Test
