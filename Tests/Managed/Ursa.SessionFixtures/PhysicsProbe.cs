using Ursa;

namespace Ursa.SessionFixtures;

public sealed class PhysicsProbe : Behaviour
{
	private RigidbodyComponent body = null!;
	private bool launched;
	private BoxColliderComponent gate = null!;
	private int overlaps;
	private bool crossed;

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
		GameObject.Layer = 31;
		var ray = new Ray(new Vector3(0, 4, 0), Vector3.Down * 2);
		LayerMask groundOnly = LayerMask.FromLayer(ground.Layer);
		if (!Physics.Raycast(ray, out var hit) || hit.GameObject != GameObject || hit.Collider != sphere ||
			hit.Rigidbody != body || hit.Transform?.Position != Transform.Position ||
			System.Math.Abs(hit.Distance - 1.75f) > 1e-4f || hit.Normal.Y < 0.999f ||
			!Physics.Raycast(ray.Origin, ray.Direction, out hit, 4, groundOnly) || hit.Collider != box ||
			hit.Rigidbody != null || hit.GameObject != ground || System.Math.Abs(hit.Point.Y) > 1e-4f ||
			Physics.Raycast(ray, out hit, 4, LayerMask.None) || hit.Collider != null || hit.GameObject != null ||
			hit.Distance != 0 || hit.Normal != Vector3.Zero || hit.Point != Vector3.Zero ||
			Physics.Raycast(ray, 1) || !Physics.Raycast(ray.Origin, Vector3.Down, 2, LayerMask.FromLayer(31)))
			throw new System.InvalidOperationException("Awake raycast identity, mask or miss result");
		if (body.Mass == 2 && !body.UseGravity && sphere.Radius == 0.25f && box.Size.X == 12 &&
			GameObject.GetComponent<RigidbodyComponent>() == body)
			GameObject.Name = "Ready";

		var sensor = Ursa.GameObject.Create("Gate");
		sensor.Layer = 2;
		sensor.Transform.Position = Vector3.Up * 1.25f;
		gate = sensor.AddComponent<BoxColliderComponent>();
		gate.Size = new Vector3(6, 0.1f, 6);
		gate.IsTrigger = true;
		if (!gate.IsTrigger || sphere.IsTrigger || box.IsTrigger)
			throw new System.InvalidOperationException("Collider trigger settings");
	}

	public override void OnTriggerEnter(ColliderComponent other)
	{
		if (other != gate || overlaps != 0 || crossed)
			throw new System.InvalidOperationException("Unexpected trigger enter");
		++overlaps;
	}

	public override void OnTriggerStay(ColliderComponent other)
	{
		if (other != gate || overlaps == 0 || crossed)
			throw new System.InvalidOperationException("Unexpected trigger stay");
		++overlaps;
	}

	public override void OnTriggerExit(ColliderComponent? other)
	{
		if (other != gate || overlaps < 2 || crossed)
			throw new System.InvalidOperationException("Unexpected trigger exit");
		crossed = true;
	}

	public override void FixedUpdate()
	{
		if (launched) return;
		body.UseGravity = true;
		body.LinearVelocity = new Vector3(1, 0, 0);
		if (!Physics.Raycast(Vector3.Up * 4, Vector3.Down, out var hit, layerMask: LayerMask.FromLayer(31)) ||
			hit.Rigidbody != body || hit.Rigidbody?.LinearVelocity != Vector3.Right || Transform.Position.Y != 2)
			throw new System.InvalidOperationException("FixedUpdate query advanced physics or changed velocity");
		launched = true;
	}

	public override void OnCollisionEnter(Collision collision)
	{
		if (!crossed || GameObject.Name != "Falling" || collision.GameObject?.Name != "Floor" ||
			collision.Collider is not BoxColliderComponent || collision.Rigidbody != null ||
			collision.Normal.Y < 0.99f || System.Math.Abs(collision.Point.Y) > 0.05f ||
			!Physics.Raycast(Transform.Position, Vector3.Down, out var hit) || hit.Collider != collision.Collider)
			throw new System.InvalidOperationException("Incorrect managed collision enter");
		GameObject.Name = "Entered";
	}

	public override void OnCollisionStay(Collision collision)
	{
		if (GameObject.Name is not ("Entered" or "Resting") || collision.Transform == null)
			throw new System.InvalidOperationException("Stay without Enter");
		GameObject.Name = "Resting";
	}

	public override void OnCollisionExit(Collision collision)
	{
		if (GameObject.Name != "Resting" || collision.Collider != null)
			throw new System.InvalidOperationException("Stale collider after destruction");
		GameObject.Name = "Exited";
	}

	public override void Update()
	{
		if (GameObject.Name == "Ready" && Transform.Position.X > 0 && body.LinearVelocity.Y < 0)
		{
			if (!Physics.Raycast(Transform.Position, Vector3.Down, out var hit, layerMask: LayerMask.FromLayer(0)) || hit.Collider is not BoxColliderComponent ||
				System.Math.Abs(hit.Distance - Transform.Position.Y) > 1e-4f)
				throw new System.InvalidOperationException("Post-step raycast missed the ground");
			GameObject.Name = "Falling";
		}
	}
}
