using Ursa;

namespace Ursa.SessionFixtures;

public sealed class PhysicsProbe : Behaviour
{
	private RigidbodyComponent body = null!;
	private bool launched;

	public override void Awake()
	{
		var ground = Ursa.GameObject.Create("Floor");
		ground.Transform.Position = new Vector3(0, -0.5f, 0);
		var box = ground.AddComponent<BoxColliderComponent>();
		box.Size = new Vector3(12, 1, 12);
		GameObject.Transform.Position = new Vector3(0, 2, 0);
		var sphere = GameObject.AddComponent<SphereColliderComponent>();
		sphere.Radius = 0.25f;
		body = GameObject.AddComponent<RigidbodyComponent>();
		body.Mass = 2;
		body.UseGravity = false;
		if (body.Mass == 2 && !body.UseGravity && sphere.Radius == 0.25f && box.Size.X == 12 &&
			GameObject.GetComponent<RigidbodyComponent>() == body)
			GameObject.Name = "Ready";
	}

	public override void FixedUpdate()
	{
		if (launched) return;
		body.UseGravity = true;
		body.LinearVelocity = new Vector3(1, 0, 0);
		launched = true;
	}

	public override void Update()
	{
		if (GameObject.Name == "Ready" && Transform.Position.X > 0 && body.LinearVelocity.Y < 0)
			GameObject.Name = "Falling";
	}
}
