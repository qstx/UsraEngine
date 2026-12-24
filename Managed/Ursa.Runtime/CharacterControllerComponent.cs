using System;
using Ursa.Bindings;

namespace Ursa;

[Flags]
public enum CollisionFlags : uint
{
	None = 0,
	Sides = 1,
	Above = 2,
	Below = 4
}

[WireValue]
public struct CharacterSettings
{
	public float Height;
	public float Radius;
	public float StepOffset;
	public float SlopeLimit;
}

[NativeComponentType("ursa.CharacterController")]
public sealed class CharacterControllerComponent : Component
{
	public CharacterSettings Settings
	{
		get => NativeRuntimeBindings.GetCharacterSettings(NativeHandle);
		set => NativeRuntimeBindings.SetCharacterSettings(NativeHandle, value);
	}

	public bool IsGrounded => NativeRuntimeBindings.GetCharacterGrounded(NativeHandle);

	public CollisionFlags Move(Vector3 displacement) =>
		(CollisionFlags)NativeRuntimeBindings.MoveCharacter(NativeHandle, displacement);
}
