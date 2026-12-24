using Ursa;

namespace Ursa.SessionFixtures;

public sealed class CharacterProbe : Behaviour
{
	private CharacterControllerComponent controller = null!;

	public override void Awake()
	{
		Transform.Position = new Vector3(-4, 2, 0);
		controller = GameObject.AddComponent<CharacterControllerComponent>();
		var settings = controller.Settings;
		settings.Height = 2;
		settings.Radius = 0.35f;
		settings.StepOffset = 0.2f;
		settings.SlopeLimit = 40;
		controller.Settings = settings;
		var flags = controller.Move(Vector3.Down * 4);
		if (controller.Settings.SlopeLimit == 40 && controller.Settings.Radius == 0.35f &&
			(flags & CollisionFlags.Below) != 0 && controller.IsGrounded && System.Math.Abs(Transform.Position.Y) < 0.03f)
			GameObject.Name = "Grounded";
	}

	public override void FixedUpdate()
	{
		var flags = controller.Move(new Vector3(0, -0.01f, 0.01f));
		if ((flags & CollisionFlags.Below) == 0 || !controller.IsGrounded)
			GameObject.Name = "LostGround";
	}
}
