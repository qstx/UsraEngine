using Ursa;

namespace Ursa.Examples;

// Attach to a character and assign a separate scene camera.
// Right-click to capture the mouse, Escape to release. Movement has no collision response.
public sealed class ThirdPersonMovement : Behaviour
{
	public CameraComponent? FollowCamera;
	public float MoveSpeed = 5;
	public float TurnSpeed = 120;
	public float MouseSensitivity = 0.2f;
	public float CameraDistance = 5;
	public float CameraHeight = 2;

	public override void Update()
	{
		InputSnapshot input = Input.Current;
		if (!input.IsFocused) return;
		bool release = input.GetKeyDown(KeyCode.Escape);
		if (release) Cursor.Locked = false;
		else if (input.GetMouseButtonDown(MouseButton.Right)) Cursor.Locked = true;

		float dt = Time.DeltaTime;
		float turn = ((input.GetKey(KeyCode.Right) ? 1 : 0) - (input.GetKey(KeyCode.Left) ? 1 : 0)) * TurnSpeed * dt;
		if (input.CursorLocked && !release) turn += input.MouseDelta.X * MouseSensitivity;
		if (turn != 0)
			Transform.Rotation = Quaternion.AngleAxis(turn, Vector3.Up) * Transform.Rotation;

		Vector3 movement = new(input.GetAxisRaw(InputAxis.Horizontal), 0, input.GetAxisRaw(InputAxis.Vertical));
		if (movement == Vector3.Zero) return;
		Vector3 direction = Vector3.ProjectOnPlane(Transform.TransformDirection(movement), Vector3.Up);
		Transform.Position += direction.Normalized * (MoveSpeed * dt);
	}

	public override void LateUpdate()
	{
		if (FollowCamera == null) return;
		Vector3 target = Transform.Position + Vector3.Up;
		Vector3 forward = Vector3.ProjectOnPlane(Transform.Forward, Vector3.Up).Normalized;
		FollowCamera.Transform.Position = target + Vector3.Up * CameraHeight - forward * CameraDistance;
		FollowCamera.LookAt(target);
	}
}
