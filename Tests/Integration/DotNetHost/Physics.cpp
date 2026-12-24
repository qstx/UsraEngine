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
	auto walker = Take(scene.CreateGameObject("Walker"));
	Take(runtime.CreateAndAdd(walker, "Ursa.SessionFixtures.CharacterProbe, Ursa.SessionFixtures"));
	SceneFrameRunner runner;
	Done(runner.Tick(scene, 1.f / 60, nullptr, {}));
	const bool observed =
	    Take(ball->Name()) == "Falling" && std::abs(Take(ball->GetLocalTransform()).position.x - 1.f / 60) < 0.0001f;
	for (int i = 0; i < 120; ++i)
	{
		Done(runner.Tick(scene, 1.f / 60, nullptr, {}));
	}
	const auto height = Take(ball->GetLocalTransform()).position.y;
	Expect(Take(ball->Name()) == "Resting", "Collision Enter/Stay did not reach C#");
	auto floor = scene.FindActiveGameObject("Floor", false);
	Expect(floor != nullptr, "Missing floor");
	Expect(Take(walker->Name()) == "Grounded" &&
	           std::abs(Take(walker->GetLocalTransform()).position.z - 1.21f) < 0.002f,
	       "C# character settings, immediate ground contact or fixed-step displacement");
	Done(floor->Destroy());
	Done(runner.Tick(scene, 1.f / 60, nullptr, {}));
	Expect(Take(ball->Name()) == "Exited", "Collision Exit did not reach C# after floor removal");
	Expect(Take(walker->Name()) == "LostGround" && Take(walker->GetLocalTransform()).position.y < -0.005f,
	       "Character retained support after floor removal");
	scene.Clear();
	Done(host.CloseScriptSession(session));
	Expect(observed, "C# Awake raycast, FixedUpdate velocity or post-step ground query failed");
	Expect(std::abs(height - 0.25f) < 0.03f, "C# sphere did not land on the box at the configured radius");
}
} // namespace Ursa::Test
