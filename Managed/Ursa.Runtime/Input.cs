using System;

namespace Ursa;

public enum KeyCode : uint
{
	Escape,
	Space,
	Left,
	Right,
	Up,
	Down,
	W,
	A,
	S,
	D,
	Unknown,
	Tab,
	Enter,
	Backspace,
	Delete,
	Home,
	End,
	PageUp,
	PageDown,
	Insert,
	LeftShift,
	RightShift,
	LeftControl,
	RightControl,
	LeftAlt,
	RightAlt,
	LeftSuper,
	RightSuper,
	B,
	C,
	E,
	F,
	G,
	H,
	I,
	J,
	K,
	L,
	M,
	N,
	O,
	P,
	Q,
	R,
	T,
	U,
	V,
	X,
	Y,
	Z,
	Digit0,
	Digit1,
	Digit2,
	Digit3,
	Digit4,
	Digit5,
	Digit6,
	Digit7,
	Digit8,
	Digit9
}

public enum MouseButton { Left, Right, Middle }

public enum InputAxis { Horizontal, Vertical, MouseX, MouseY, ScrollWheel }

public readonly struct InputSnapshot
{
	private readonly InputState state;
	internal InputSnapshot(InputState value) => state = value;

	public bool IsFocused => state.Focused;
	public bool CursorLocked => state.Locked;
	public Vector2 MousePosition => state.Position;
	public Vector2 MouseDelta => state.Delta;
	public Vector2 MouseScrollDelta => state.Scroll;
	public bool GetKey(KeyCode key) => HasKey(state.Keys, key);
	public bool GetKeyDown(KeyCode key) => HasKey(state.Pressed, key);
	public bool GetKeyUp(KeyCode key) => HasKey(state.Released, key);
	public bool GetMouseButton(MouseButton button) => HasButton(state.Buttons, button);
	public bool GetMouseButtonDown(MouseButton button) => HasButton(state.ButtonsPressed, button);
	public bool GetMouseButtonUp(MouseButton button) => HasButton(state.ButtonsReleased, button);

	public float GetAxisRaw(InputAxis axis) => axis switch
	{
		InputAxis.Horizontal => Direction(KeyCode.A, KeyCode.D),
		InputAxis.Vertical => Direction(KeyCode.S, KeyCode.W),
		InputAxis.MouseX => MouseDelta.X,
		InputAxis.MouseY => MouseDelta.Y,
		InputAxis.ScrollWheel => MouseScrollDelta.Y,
		_ => throw new ArgumentOutOfRangeException(nameof(axis))
	};

	private float Direction(KeyCode negative, KeyCode positive) =>
		(GetKey(positive) ? 1 : 0) - (GetKey(negative) ? 1 : 0);

	private static bool HasKey(ulong mask, KeyCode key) =>
		(uint)key <= (uint)KeyCode.Digit9 && key != KeyCode.Unknown && (mask & (1UL << (int)key)) != 0;

	private static bool HasButton(uint mask, MouseButton button) =>
		(uint)button <= (uint)MouseButton.Middle && (mask & (1u << (int)button)) != 0;
}

public static class Input
{
	public static InputSnapshot Current => new(NativeRuntimeBindings.GetInput());
	public static bool IsFocused => Current.IsFocused;
	public static Vector2 MousePosition => Current.MousePosition;
	public static Vector2 MouseDelta => Current.MouseDelta;
	public static Vector2 MouseScrollDelta => Current.MouseScrollDelta;
	public static bool GetKey(KeyCode key) => Current.GetKey(key);
	public static bool GetKeyDown(KeyCode key) => Current.GetKeyDown(key);
	public static bool GetKeyUp(KeyCode key) => Current.GetKeyUp(key);
	public static bool GetMouseButton(MouseButton button) => Current.GetMouseButton(button);
	public static bool GetMouseButtonDown(MouseButton button) => Current.GetMouseButtonDown(button);
	public static bool GetMouseButtonUp(MouseButton button) => Current.GetMouseButtonUp(button);
	public static float GetAxisRaw(InputAxis axis) => Current.GetAxisRaw(axis);
}

public static class Cursor
{
	public static bool Locked
	{
		get => Input.Current.CursorLocked;
		set => NativeRuntimeBindings.SetCursorLocked(value);
	}
}
