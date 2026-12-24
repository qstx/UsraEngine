using System;
using System.Collections.Generic;
using System.Linq;
using Ursa;

internal static unsafe partial class Program
{
	private static void ExpectInvalidOperation(Action operation, string label)
	{
		try { operation(); }
		catch (InvalidOperationException) { return; }
		throw new InvalidOperationException(label);
	}

	private static void TestRuntimeIdentity()
	{
		GameObject original = GameObject.Create("A");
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
