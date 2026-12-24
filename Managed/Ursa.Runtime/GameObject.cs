using System;
using System.Collections.Generic;

namespace Ursa;

[Ursa.Bindings.WireValue]
public enum PrimitiveType { Cube = 0, Sphere = 1, Capsule = 2, Cylinder = 3, Plane = 4, Quad = 5 }

public sealed class GameObject : IEquatable<GameObject>
{
	public InstanceId GetInstanceID() => new(handle);

	public bool Equals(GameObject? other) => other is not null && GetInstanceID() == other.GetInstanceID();
	public override bool Equals(object? obj) => obj is GameObject other && Equals(other);
	public override int GetHashCode() => GetInstanceID().GetHashCode();
	public static bool operator ==(GameObject? a, GameObject? b) => a is null ? b is null : a.Equals(b);
	public static bool operator !=(GameObject? a, GameObject? b) => !(a == b);

	private readonly NativeHandle handle;
	private Transform? transform;

	private GameObject(NativeHandle handle)
	{
		this.handle = handle;
	}

	internal NativeHandle Handle => handle;

	internal string PersistentId => EngineApi.GetGameObjectPersistentId(handle);

	public string Name
	{
		get => EngineApi.GetName(handle);
		set => EngineApi.SetName(handle, value ?? throw new ArgumentNullException(nameof(value)));
	}

	public bool ActiveSelf
	{
		get => EngineApi.GetActive(handle);
		set => EngineApi.SetActive(handle, value);
	}

	public int Layer
	{
		get => NativeRuntimeBindings.GetLayer(handle);
		set
		{
			if (value < 0 || value >= LayerMask.Count) throw new ArgumentOutOfRangeException(nameof(value));
			NativeRuntimeBindings.SetLayer(handle, value);
		}
	}

	public bool ActiveInHierarchy => NativeRuntimeBindings.GetActiveInHierarchy(handle);

	public string Tag
	{
		get => NativeRuntimeBindings.GetTag(handle);
		set => NativeRuntimeBindings.SetTag(handle, value ?? throw new ArgumentNullException(nameof(value)));
	}

	public bool CompareTag(string tag) => string.Equals(Tag, tag, StringComparison.Ordinal);

	/// <summary>Find an active object by exact name in the current scene.</summary>
	public static GameObject? Find(string name) => FindActive(name, false);

	public static GameObject? FindWithTag(string tag) => FindActive(tag, true);

	private static GameObject? FindActive(string query, bool byTag)
	{
		ArgumentNullException.ThrowIfNull(query);
		NativeHandle found = NativeRuntimeBindings.FindActiveGameObject(query, byTag);
		return found.sessionId == 0 ? null : FromHandle(found);
	}

	public GameObject? Parent
	{
		get
		{
			NativeHandle parent = EngineApi.GetParent(handle);
			return parent.sessionId == 0 ? null : FromHandle(parent);
		}
		set => EngineApi.SetParent(handle, value?.handle ?? default);
	}

	public void Destroy(float delaySeconds = 0)
	{
		if (!float.IsFinite(delaySeconds) || delaySeconds < 0)
			throw new ArgumentOutOfRangeException(nameof(delaySeconds));
		NativeRuntimeBindings.DestroyGameObject(handle, delaySeconds);
	}

	public GameObject[] GetChildren()
	{
		NativeHandle[] children = NativeRuntimeBindings.GetChildren(handle);
		var result = new GameObject[children.Length];
		for (int index = 0; index < children.Length; ++index) result[index] = FromHandle(children[index]);
		return result;
	}

	public bool TryGetComponent<T>([System.Diagnostics.CodeAnalysis.NotNullWhen(true)] out T? component) where T : Component
	{
		component = GetComponent<T>();
		return component != null;
	}

	public T? GetComponentInChildren<T>(bool includeInactive = false) where T : Component =>
		FirstComponent<T>(SelfAndDescendants(includeInactive));

	public T[] GetComponentsInChildren<T>(bool includeInactive = false) where T : Component =>
		CollectComponents<T>(SelfAndDescendants(includeInactive));

	public T? GetComponentInParent<T>(bool includeInactive = false) where T : Component =>
		FirstComponent<T>(SelfAndAncestors(includeInactive));

	public T[] GetComponentsInParent<T>(bool includeInactive = false) where T : Component =>
		CollectComponents<T>(SelfAndAncestors(includeInactive));

	private static T? FirstComponent<T>(IEnumerable<GameObject> nodes) where T : Component
	{
		foreach (GameObject node in nodes)
			if (node.TryGetComponent<T>(out var component)) return component;
		return null;
	}

	private static T[] CollectComponents<T>(IEnumerable<GameObject> nodes) where T : Component
	{
		var found = new List<T>();
		foreach (GameObject node in nodes) found.AddRange(node.GetComponents<T>());
		return found.ToArray();
	}

	// Always search the caller. Once an ancestor is inactive the whole subtree is inactive.
	private IEnumerable<GameObject> SelfAndDescendants(bool includeInactive)
	{
		yield return this;
		if (!includeInactive && !ActiveInHierarchy) yield break;
		var pending = new Stack<GameObject>();
		GameObject node = this;
		while (true)
		{
			GameObject[] children = node.GetChildren();
			for (int i = children.Length - 1; i >= 0; --i)
				if (includeInactive || children[i].ActiveSelf) pending.Push(children[i]);
			if (pending.Count == 0) yield break;
			node = pending.Pop();
			yield return node;
		}
	}

	private IEnumerable<GameObject> SelfAndAncestors(bool includeInactive)
	{
		yield return this;
		for (GameObject? node = Parent; node != null; node = node.Parent)
			if (includeInactive || node.ActiveInHierarchy) yield return node;
	}

	public Transform Transform => transform ??= new Transform(handle);

	public T AddComponent<T>() where T : Component, new()
	{
		var component = new T();
		if (component is Behaviour behaviour)
		{
			behaviour.Attach(this);
			ulong token = BehaviourRegistry.Register(behaviour);
			try
			{
				NativeHandle scriptHandle = EngineApi.AddBehaviour(handle,
					typeof(T).AssemblyQualifiedName ?? throw new InvalidOperationException("Behaviour type has no assembly name."),
					token);
				behaviour.AttachNative(this, scriptHandle);
			}
			catch
			{
				BehaviourRegistry.Destroy(token);
				throw;
			}
			return component;
		}
		string typeId = Component.TypeIdFor<T>();
		component.AttachNative(this, EngineApi.AddComponent(handle, typeId));
		return component;
	}

	public T? GetComponent<T>() where T : Component
	{
		foreach (NativeHandle componentHandle in NativeRuntimeBindings.GetComponents(handle))
		{
			Component? component = Component.FromNativeHandle(componentHandle, typeof(T));
			if (component is T found) return found;
		}
		return null;
	}

	public T[] GetComponents<T>() where T : Component
	{
		var found = new List<T>();
		foreach (NativeHandle componentHandle in NativeRuntimeBindings.GetComponents(handle))
		{
			Component? component = Component.FromNativeHandle(componentHandle, typeof(T));
			if (component is T matching) found.Add(matching);
		}
		return found.ToArray();
	}

	/// <summary>Creates a new scene root from a prefab in the current resource session.</summary>
	public static GameObject Instantiate(AssetReference prefab)
	{
		if (string.IsNullOrEmpty(prefab.Guid) || prefab.Guid == Guid.Empty.ToString("D"))
			throw new ArgumentException("A prefab asset GUID is required.", nameof(prefab));
		return FromHandle(NativeRuntimeBindings.InstantiatePrefab(prefab.Guid, prefab.LocalFileId));
	}

	public static GameObject CreatePrimitive(PrimitiveType type = PrimitiveType.Cube)
	{
		return FromHandle(NativeRuntimeBindings.CreatePrimitive(type));
	}

	public static GameObject Create(string name = "GameObject")
	{
		return EngineApi.CreateGameObject(name);
	}

	internal static GameObject FromHandle(NativeHandle handle)
	{
		if (handle.sessionId == 0 || handle.reserved != 0 || handle.kind != 1)
		{
			throw new InvalidOperationException("The native handle is not a valid GameObject handle.");
		}
		return new GameObject(handle);
	}

	internal static GameObject FromPersistentId(string persistentId)
	{
		return FromHandle(EngineApi.ResolveGameObjectPersistentId(persistentId));
	}
}
