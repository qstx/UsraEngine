using System;
using System.Collections.Generic;
using System.Linq;
using Ursa;

internal static unsafe partial class Program
{
	private static HashSet<KeyCode>? heldKeys;

	private static void TestThirdPersonMovement()
	{
		GameObject actor = GameObject.Create(), rig = GameObject.Create();
		var movement = actor.AddComponent<Ursa.Examples.ThirdPersonMovement>();
		CameraComponent camera = rig.AddComponent<CameraComponent>();
		movement.FollowCamera = camera;
		ulong token = BehaviourRegistry.TokenFor(movement);
		var original = fakeInput;
		try
		{
			fakeInput = new()
			{
				F_Focused = 1, F_Buttons = 2, F_ButtonsPressed = 2, F_ButtonsReleased = 1,
				F_Position = new() { F_X = 150, F_Y = 120 }, F_Delta = new() { F_X = 10, F_Y = -5 },
				F_Scroll = new() { F_Y = 2 }, F_Released = 1UL << (int)KeyCode.Digit9
			};
			heldKeys = [KeyCode.D, KeyCode.A, KeyCode.W];
			int calls = runtimeCallCount;
			InputSnapshot sample = Input.Current;
			Expect(sample.GetAxisRaw(InputAxis.Horizontal) == 0 && sample.GetAxisRaw(InputAxis.Vertical) == 1 &&
				sample.MousePosition == new Vector2(150, 120) && sample.GetAxisRaw(InputAxis.MouseY) == -5 &&
				sample.GetAxisRaw(InputAxis.ScrollWheel) == 2 && sample.GetMouseButton(MouseButton.Right) &&
				sample.GetMouseButtonDown(MouseButton.Right) && sample.GetMouseButtonUp(MouseButton.Left) &&
				sample.GetKeyUp(KeyCode.Digit9) && !sample.GetKey((KeyCode)71) && !sample.GetMouseButton((MouseButton)33) &&
				runtimeCallCount == calls + 1, "Input snapshot must use a single call and reject out-of-range bits");
			fakeInput.F_ButtonsPressed = 0;
			heldKeys = [KeyCode.W, KeyCode.D];
			BehaviourRegistry.Invoke(token, 4);
			BehaviourRegistry.Invoke(token, 5);
			Vector3 diagonal = new Vector3(1, 0, 1).Normalized * 0.08f;
			ExpectNear(actor.Transform.Position, diagonal, "Diagonal keyboard speed");
			ExpectNear(rig.Transform.Position, diagonal + new Vector3(0, 3, -5), "Follow after movement");
			ExpectNear(camera.ViewDirection, new Vector3(0, -2, 5).Normalized, "Tracking the character");
			heldKeys = [KeyCode.Right];
			BehaviourRegistry.Invoke(token, 4);
			ExpectNear(actor.Transform.Position, diagonal, "Turning in place");
			ExpectNear(actor.Transform.Forward, Quaternion.Euler(0, 1.92f, 0) * Vector3.Forward, "Keyboard yaw");
			heldKeys = [KeyCode.W];
			BehaviourRegistry.Invoke(token, 4);
			ExpectNear(actor.Transform.Position, diagonal + actor.Transform.Forward * 0.08f, "Move after turning");
			heldKeys = [];
			fakeInput.F_ButtonsPressed = 2;
			BehaviourRegistry.Invoke(token, 4);
			Expect(Cursor.Locked && !sample.CursorLocked, "Mouse capture mutated a prior snapshot");
			fakeInput.F_ButtonsPressed = 0;
			BehaviourRegistry.Invoke(token, 4);
			ExpectNear(actor.Transform.Forward, Quaternion.Euler(0, 3.92f, 0) * Vector3.Forward, "Mouse yaw in pixels");
			fakeInput.F_Pressed = 1UL << (int)KeyCode.Escape;
			BehaviourRegistry.Invoke(token, 4);
			Expect(!Cursor.Locked, "Escape did not release the cursor");
			ExpectNear(actor.Transform.Forward, Quaternion.Euler(0, 3.92f, 0) * Vector3.Forward, "Escape frame yaw");
		}
		finally
		{
			heldKeys = null;
			fakeInput = original;
			movement.Remove();
			BehaviourRegistry.Destroy(token);
			camera.Remove();
			actor.Destroy();
			rig.Destroy();
		}
	}

	private static void ExpectInvalidOperation(Action operation, string label)
	{
		try { operation(); }
		catch (InvalidOperationException) { return; }
		throw new InvalidOperationException(label);
	}

	private static void TestRuntimeIdentity()
	{
		GameObject original = GameObject.Create("A");
		foreach (float delay in new[] { -1f, float.NaN, float.PositiveInfinity, float.NegativeInfinity })
		{
			try { original.Destroy(delay); }
			catch (ArgumentOutOfRangeException) { continue; }
			throw new InvalidOperationException("Invalid destroy delay accepted");
		}
		original.Destroy(0.25f);
		Expect(original.Name == "A", "Scheduling destruction invalidated a live wrapper");
		GameObject alias = GameObject.FromPersistentId(original.PersistentId);
		var objects = new Dictionary<GameObject, int> { [original] = 1 };
		Expect(!ReferenceEquals(original, alias) && original == alias && objects[alias] == 1 &&
			original.Transform == alias.Transform && alias.Transform.GameObject == original &&
			original.Transform.GetInstanceID() != original.GetInstanceID(), "Wrapper identity or dictionary lookup");
		NativeHandle reused = original.Handle;
		reused.generation++;
		NativeHandle restarted = original.Handle;
		restarted.sessionId++;
		GameObject next = GameObject.FromHandle(reused);
		GameObject otherPlay = GameObject.FromHandle(restarted);
		Expect(original != next && original != otherPlay && original.Transform != next.Transform &&
			!objects.ContainsKey(next) && !objects.ContainsKey(otherPlay), "Reused slot or separate session aliased");
		ExpectInvalidOperation(() => _ = next.Name, "Wrong generation resolved");
		ExpectInvalidOperation(() => _ = otherPlay.Name, "Wrong session resolved");

		var camera = original.AddComponent<CameraComponent>();
		var another = alias.GetComponent<CameraComponent>()!;
		var components = new HashSet<Component> { camera };
		Expect(another == camera && components.Contains(another) && another.GameObject == original &&
			camera.GetInstanceID() != original.GetInstanceID(), "Component equality, kind or hash");
		Expect(new CameraComponent() != new CameraComponent(), "Unbound components aliased");
		InstanceId id = camera.GetInstanceID();
		camera.Remove();
		Expect(another == camera && id == another.GetInstanceID() && components.Contains(another), "Removed component identity changed");
		ExpectInvalidOperation(() => _ = another.Enabled, "Removed component resolved");
		original.Destroy();
		Expect(alias is not null && alias == original && objects[alias] == 1, "Destroyed wrapper lost identity");
		ExpectInvalidOperation(() => _ = original.Name, "Destroyed object resolved");
	}

	private static void TestRuntimeTransform()
	{
		Transform parent = GameObject.Create().Transform;
		Transform child = GameObject.Create().Transform;
		parent.LocalPosition = new(10, 20, 30);
		parent.LocalScale = new(2, 3, 4);
		parent.LocalRotation = Quaternion.Euler(0, 90, 0);
		child.LocalPosition = Vector3.One;
		child.LocalRotation = Quaternion.Euler(90, 0, 0);
		child.Parent = parent;
		Expect(child.Parent == parent && parent.ChildCount == 1 && parent.GetChild(0) == child, "Hierarchy access");
		int calls = runtimeCallCount;
		ExpectNear(child.TransformPoint(Vector3.Zero), new(14, 23, 28), "World origin");
		Expect(runtimeCallCount == calls + 1, "World matrix lookup must use one native call");
		ExpectNear(child.Position, new(14, 23, 28), "World position under rotated parent");
		ExpectNear(child.TransformVector(Vector3.Forward), new(0, -3, 0), "Scaled vector");
		calls = runtimeCallCount;
		ExpectNear(child.Forward, Vector3.Down, "Direction ignores non-uniform scale");
		Expect(runtimeCallCount == calls + 1, "World rotation lookup must use one native call");
		ExpectNear(child.InverseTransformDirection(child.TransformDirection(Vector3.One)), Vector3.One, "Direction round trip");
		ExpectNear(child.InverseTransformPoint(child.TransformPoint(Vector3.One)), Vector3.One, "Point round trip");
		ExpectNear(child.InverseTransformVector(child.TransformVector(Vector3.One)), Vector3.One, "Vector round trip");
		calls = runtimeCallCount;
		child.Rotation = Quaternion.Identity;
		Expect(runtimeCallCount == calls + 1, "Setting world rotation must use one native call");
		ExpectNear(child.Forward, Vector3.Forward, "World rotation setter");
		ExpectNear(child.LocalRotation * Vector3.Forward, Vector3.Left, "Parent rotation cancellation");
		parent.LocalScale = new(1, 0, 1);
		ExpectInvalidOperation(() => child.InverseTransformPoint(Vector3.Zero), "Singular parent inverse accepted");
		ExpectNear(child.Right, Vector3.Right, "Singular scale affected direction");
		child.Parent = null;
		child.LookAt(child.Position + Vector3.Right);
		ExpectNear(child.Forward, Vector3.Right, "Gameplay look direction");
		child.LookAt(child.Position);
		ExpectNear(child.Forward, Vector3.Right, "LookAt self must preserve orientation");
		CameraComponent camera = child.GameObject.AddComponent<CameraComponent>();
		camera.LookAt(child.Position + Vector3.Left);
		ExpectNear(camera.ViewDirection, Vector3.Left, "Camera must look along local -Z");
		parent.LocalScale = new(2, 3, 4);
		parent.LocalPosition = child.LocalPosition = Vector3.Zero;
		child.Parent = parent;
		camera.LookAt(Vector3.One);
		ExpectNear(camera.ViewDirection, Vector3.One.Normalized, "Camera ray under scaled parent");
		child.Parent = null;
		camera.Remove();
		child.GameObject.Destroy();
		parent.GameObject.Destroy();
	}

	private static void TestRuntimeQueries()
	{
		foreach (var type in Enum.GetValues<PrimitiveType>())
		{
			var primitive = GameObject.CreatePrimitive(type);
			Expect(primitive.Name == type.ToString(), "Primitive type was lost in the generated binding");
			primitive.Destroy();
		}
		GameObject root = GameObject.Create("R"), child = GameObject.Create("C");
		child.Parent = root;
		child.Tag = "目标";
		ExpectInvalidOperation(() => child.Tag = "", "Empty tag accepted");
		ExpectInvalidOperation(() => child.Tag = new string('界', 86), "Tag exceeded 256 UTF-8 bytes");
		Expect(child.CompareTag("目标") && GameObject.FindWithTag("目标") == child &&
			GameObject.Find("C") == child && GameObject.Find("not present") == null, "Scene lookup");
		var r = root.AddComponent<CameraComponent>();
		var c = child.AddComponent<CameraComponent>();
		Expect(root.TryGetComponent<CameraComponent>(out var first) && first == r &&
			!root.TryGetComponent<Behaviour>(out var missing) && missing == null, "TryGetComponent");
		Expect(root.GetComponentsInChildren<CameraComponent>().SequenceEqual([r, c]), "Active root and child");
		child.ActiveSelf = false;
		Expect(r.GetComponentsInChildren<CameraComponent>().SequenceEqual([r]), "Inactive child");
		child.ActiveSelf = true;
		root.ActiveSelf = false;
		int calls = runtimeCallCount;
		Expect(!child.ActiveInHierarchy && runtimeCallCount == calls + 1, "Hierarchy state must use one native call");
		Expect(GameObject.FindWithTag("目标") == null && GameObject.Find("C") == null,
			"Scene lookup returned a child of an inactive root");
		Expect(root.GetComponentsInChildren<CameraComponent>().SequenceEqual([r]) &&
			root.GetComponentInChildren<CameraComponent>() == r, "Inactive caller must be searched");
		Expect(root.GetComponentsInChildren<CameraComponent>(true).SequenceEqual([r, c]), "Include inactive descendants");
		Expect(c.GetComponentsInParent<CameraComponent>().SequenceEqual([c]) &&
			c.GetComponentsInParent<CameraComponent>(true).SequenceEqual([c, r]), "Ancestor order or inactive filter");
		root.ActiveSelf = true;
		var second = child.AddComponent<CameraComponent>();
		Expect(c.GetComponentInParent<CameraComponent>() == c && c.GetComponents<CameraComponent>().SequenceEqual([c, second]) &&
			root.GetComponentsInChildren<CameraComponent>().SequenceEqual([r, c, second]), "Duplicate component order");
		c.Remove();
		second.Remove();
		Expect(child.GetComponentInParent<CameraComponent>() == r, "Parent lookup after removal");
		r.Remove();
		child.Destroy();
		root.Destroy();
	}
}
