using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using Ursa;

namespace Ursa.Editor;

[AttributeUsage(AttributeTargets.Method, AllowMultiple = false)]
public sealed class MenuItemAttribute : Attribute
{
	public MenuItemAttribute(string path) { Path = path; }

	public string Path { get; }
}

[AttributeUsage(AttributeTargets.Class, AllowMultiple = false)]
public sealed class EditorWindowMenuAttribute : Attribute
{
	public EditorWindowMenuAttribute(string path) { Path = path; }

	public string Path { get; }
}

[AttributeUsage(AttributeTargets.Class, AllowMultiple = false, Inherited = false)]
public sealed class CustomEditorAttribute : Attribute
{
	public CustomEditorAttribute(Type inspectedType, bool editorForChildClasses = false)
	{
		ArgumentNullException.ThrowIfNull(inspectedType);
		if (inspectedType.ContainsGenericParameters || !InspectorTargetMatching.Supports(inspectedType))
			throw new ArgumentException("CustomEditor target must be a closed Component, GameObject, ScriptableObject, resource or AssetImporter type.", nameof(inspectedType));
		InspectedType = inspectedType;
		EditorForChildClasses = editorForChildClasses;
	}

	public Type InspectedType { get; }
	public bool EditorForChildClasses { get; }
}

[AttributeUsage(AttributeTargets.Class, AllowMultiple = false, Inherited = false)]
internal sealed class BuiltinEditorAttribute : Attribute
{
}

[AttributeUsage(AttributeTargets.Class, Inherited = false)]
public sealed class CanEditMultipleObjectsAttribute : Attribute
{
}

public abstract class Inspector
{
	public SerializedObject SerializedObject { get; internal set; } = null!;
	internal Type TargetType { get; set; } = null!;
	internal PreviewLifetime PreviewLifetime { get; } = new();
	private InspectorTargetScope? targetScope;
	private string gameObjectNameEditKey = string.Empty;
	private string gameObjectNameDraft = string.Empty;
	private bool gameObjectNameDirty;
	private bool gameObjectNameWasActive;
	public virtual object Target => (targetScope ??= InspectorTargetScope.Create(TargetType)).Target;
	public virtual object[] Targets => (targetScope ??= InspectorTargetScope.Create(TargetType)).Targets;
	internal virtual void SynchronizeTarget() => targetScope?.Synchronize();
	internal void ReleaseTarget() { targetScope?.Dispose(); targetScope = null; }

	public virtual void OnInspectorGUI() => DrawDefaultInspector();
	public virtual void OnComponentContextMenuGUI()
	{
		uint state = EditorContext.ComponentMenuState;
		const uint showReset = 1u << 0, canReset = 1u << 1, showCopy = 1u << 2;
		const uint showPasteValues = 1u << 3, canPasteValues = 1u << 4, showPasteAsNew = 1u << 5;
		const uint canPasteAsNew = 1u << 6, showMoveUp = 1u << 7, canMoveUp = 1u << 8;
		const uint showMoveDown = 1u << 9, canMoveDown = 1u << 10, showRemove = 1u << 11, canRemove = 1u << 12;
		if ((state & showReset) != 0 && EditorGui.MenuItem("Reset", (state & canReset) != 0))
			EditorContext.SetComponentMenuCommand(1);
		if ((state & (showCopy | showPasteValues | showPasteAsNew)) != 0) EditorGui.Separator();
		if ((state & showCopy) != 0 && EditorGui.MenuItem("Copy Component"))
			EditorContext.SetComponentMenuCommand(2);
		if ((state & showPasteValues) != 0 && EditorGui.MenuItem("Paste Component Values", (state & canPasteValues) != 0))
			EditorContext.SetComponentMenuCommand(3);
		if ((state & showPasteAsNew) != 0 && EditorGui.MenuItem("Paste Component As New", (state & canPasteAsNew) != 0))
			EditorContext.SetComponentMenuCommand(4);
		if ((state & (showMoveUp | showMoveDown)) != 0) EditorGui.Separator();
		if ((state & showMoveUp) != 0 && EditorGui.MenuItem("Move Up", (state & canMoveUp) != 0))
			EditorContext.SetComponentMenuCommand(5);
		if ((state & showMoveDown) != 0 && EditorGui.MenuItem("Move Down", (state & canMoveDown) != 0))
			EditorContext.SetComponentMenuCommand(6);
		if ((state & showRemove) != 0)
		{
			EditorGui.Separator();
			if (EditorGui.MenuItem("Remove Component", (state & canRemove) != 0))
				EditorContext.SetComponentMenuCommand(7);
		}
	}
	public virtual void OnComponentHeaderGUI()
	{
		if (Target is not Behaviour behaviour) return;
		bool enabled = behaviour.Enabled;
		bool edited = EditorGui.Toggle("##ComponentEnabled", enabled);
		if (edited != enabled || EditorGui.IsLastControlEdited) behaviour.Enabled = edited;
		EditorGui.SameLine();
		string caption = ScriptFieldInspectorMetadata.DisplayName(TargetType.Name);
		EditorGui.InspectorComponentHeader(behaviour.TypeId, caption + " (Script)", scriptComponent: true);
	}
	public virtual void OnGameObjectHeaderGUI()
	{
		SerializedProperty active = SerializedObject.FindProperty("active");
		SerializedProperty name = SerializedObject.FindProperty("name");
		SerializedProperty isStatic = SerializedObject.FindProperty("static");
		string originalName = name.StringValue ?? string.Empty;
		string currentKey = string.Empty;
		foreach (object target in SerializedObject.TargetObjects)
			currentKey += ((GameObject)target).PersistentId + ";";
		if (currentKey != gameObjectNameEditKey)
		{
			gameObjectNameEditKey = currentKey;
			gameObjectNameDraft = originalName;
			gameObjectNameDirty = false;
			gameObjectNameWasActive = false;
		}
		if (!gameObjectNameDirty) gameObjectNameDraft = originalName;
		bool changed = false;

		double dpiScale = EditorGui.FontSize / 16;
		EditorGui.SameLine();
		bool editedActive = EditorGui.Toggle("##GameObjectActive", active.BoolValue,
			active.HasMultipleDifferentValues);
		if (editedActive != active.BoolValue || active.HasMultipleDifferentValues && EditorGui.IsLastControlEdited)
		{
			active.BoolValue = editedActive;
			changed = true;
		}

		EditorGui.SameLine();
		bool multipleTargets = SerializedObject.TargetObjects.Length > 1;
		EditorGui.SetNextItemWidth((multipleTargets ? -119 : -78) * dpiScale);
		string editedName = EditorGui.TextField("##GameObjectName", gameObjectNameDraft,
			name.HasMultipleDifferentValues);
		bool nameFieldActive = EditorGui.IsLastControlActive();
		bool cancelledName = gameObjectNameWasActive && !nameFieldActive && EditorGui.IsEditorKeyPressed(15);
		gameObjectNameWasActive = nameFieldActive;
		if (cancelledName)
		{
			gameObjectNameDraft = originalName;
			gameObjectNameDirty = false;
		}
		else if (editedName != gameObjectNameDraft ||
		         name.HasMultipleDifferentValues && EditorGui.IsLastControlEdited)
		{
			gameObjectNameDraft = editedName;
			gameObjectNameDirty = true;
		}
		if (!nameFieldActive && gameObjectNameDirty)
		{
			name.StringValue = gameObjectNameDraft.Length == 0
				? originalName
				: gameObjectNameDraft[..Math.Min(gameObjectNameDraft.Length, 256)];
			gameObjectNameDraft = name.StringValue ?? originalName;
			gameObjectNameDirty = false;
			changed = true;
		}

		if (multipleTargets)
		{
			EditorGui.SameLine();
			string selectionCount = SerializedObject.TargetObjects.Length.ToString(
				System.Globalization.CultureInfo.InvariantCulture);
			EditorGui.TextWithTooltip($"({selectionCount})", $"{selectionCount} Objects Selected");
		}

		EditorGui.SameLine();
		bool editedStatic = EditorGui.ToggleLeft("Static", isStatic.BoolValue,
			isStatic.HasMultipleDifferentValues);
		if (editedStatic != isStatic.BoolValue || isStatic.HasMultipleDifferentValues && EditorGui.IsLastControlEdited)
		{
			isStatic.BoolValue = editedStatic;
			changed = true;
		}

		SerializedProperty tag = SerializedObject.FindProperty("tag");
		string[] tags = EditorContext.ProjectTags;
		var tagOptions = new string[tags.Length + 1];
		Array.Copy(tags, tagOptions, tags.Length);
		tagOptions[^1] = "Add Tag...";
		int selectedTag = Array.IndexOf(tags, tag.StringValue ?? string.Empty);
		bool stacked = EditorGui.ContentRegionAvailableWidth < 246 * dpiScale;
		double tagLayerWidth = stacked ? EditorGui.ContentRegionAvailableWidth - 51 * dpiScale :
			(EditorGui.ContentRegionAvailableWidth - 89 * dpiScale) * 0.5;
		EditorGui.Text("Tag");
		EditorGui.SameLine();
		EditorGui.SetNextItemWidth(tagLayerWidth);
		int editedTag = EditorGui.Popup("##Tag", selectedTag, tagOptions, tag.HasMultipleDifferentValues);
		if (editedTag == tags.Length)
		{
			EditorContext.OpenTagLayerSettings(false);
		}
		else if (editedTag >= 0 && editedTag < tags.Length &&
		         (editedTag != selectedTag || tag.HasMultipleDifferentValues && EditorGui.IsLastControlEdited))
		{
			tag.StringValue = tags[editedTag];
			changed = true;
		}

		SerializedProperty layer = SerializedObject.FindProperty("layer");
		string[] layerNames = EditorContext.ProjectLayers;
		string[] layers = layerNames.Select((value, index) =>
			string.IsNullOrEmpty(value) ? $"Layer {index}" : value).ToArray();
		Array.Resize(ref layers, layers.Length + 1);
		layers[^1] = "Add Layer...";
		int selectedLayer = layer.ULongValue < (ulong)layerNames.Length ? (int)layer.ULongValue : -1;
		if (!stacked) EditorGui.SameLine();
		EditorGui.Text("Layer");
		EditorGui.SameLine();
		EditorGui.SetNextItemWidth(tagLayerWidth);
		int editedLayer = EditorGui.Popup("##Layer", selectedLayer, layers, layer.HasMultipleDifferentValues);
		if (editedLayer == layerNames.Length)
		{
			EditorContext.OpenTagLayerSettings(true);
		}
		else if (editedLayer >= 0 && editedLayer < layerNames.Length &&
		         (editedLayer != selectedLayer || layer.HasMultipleDifferentValues && EditorGui.IsLastControlEdited))
		{
			layer.ULongValue = (ulong)editedLayer;
			changed = true;
		}

		if (changed) SerializedObject.ApplyModifiedProperties();
	}
	public virtual void OnTransformActionsGUI() { }
	public virtual void OnEnable() { }
	public virtual void OnDisable() { }
	public virtual bool HasPreviewGUI() => false;
	public virtual void OnPreviewSettings() { }
	public virtual void OnPreviewGUI(Rect rect) { }
	public virtual void OnInteractivePreviewGUI(Rect rect) => OnPreviewGUI(rect);
	public virtual string GetInfoString() => string.Empty;
	public virtual bool RequiresConstantRepaint() => false;

	protected bool DrawDefaultInspector() => SerializedObject.DrawDefaultInspectorManaged();
}

public abstract class EditorWindow
{
	public virtual string Title => GetType().Name;

	public abstract void OnGUI();
}

internal sealed class ExtensionRegistry : IEditorExtensionSession
{
	private readonly List<EditorExtensionInfo> descriptors = new();
	private readonly Dictionary<string, Action> callbacks = new(StringComparer.Ordinal);
	private readonly HashSet<string> disabled = new(StringComparer.Ordinal);
	private readonly List<Inspector> inspectors = new();
	private readonly Dictionary<string, (Type Inspector, Type? MultiInspector, Type Target)> inspectorTypes = new(StringComparer.Ordinal);
	private readonly Dictionary<ulong, (string Id, Inspector Value)> previews = new();
	private readonly HashSet<ulong> failedPreviews = new();
	private readonly PropertyDrawers drawers = new();
	private SerializedObject CreateSerializedObject(Inspector inspector)
		=> inspector is AssetImporterEditor
			? new SerializedObject(Array.Empty<object>(), drawers, inspector.TargetType)
			: new SerializedObject(inspector.Targets, drawers, inspector.TargetType);

	private void InvokeInspector(Inspector inspector, Inspector? multiInspector, Action<Inspector> draw)
	{
		Inspector activeInspector = inspector;
		SerializedObject serializedObject = CreateSerializedObject(inspector);
		if (multiInspector != null && multiInspector != inspector && serializedObject.TargetObjects.Length > 1)
		{
			inspector.ReleaseTarget();
			activeInspector = multiInspector;
			serializedObject = CreateSerializedObject(activeInspector);
		}
		activeInspector.SerializedObject = serializedObject;
		try
		{
			draw(activeInspector);
			activeInspector.SynchronizeTarget();
		}
		finally
		{
			activeInspector.ReleaseTarget();
			if (activeInspector != inspector) inspector.ReleaseTarget();
		}
	}

	private Type ResolvePreviewInspectorType((Type Inspector, Type? MultiInspector, Type Target) binding)
	{
		if (binding.MultiInspector == null || binding.MultiInspector == binding.Inspector) return binding.Inspector;
		var probe = (Inspector)Activator.CreateInstance(binding.Inspector)!;
		probe.TargetType = binding.Target;
		try
		{
			return CreateSerializedObject(probe).TargetObjects.Length > 1
				? binding.MultiInspector
				: binding.Inspector;
		}
		finally { probe.ReleaseTarget(); }
	}

	// Called through reflection by the stable host; no project delegate is exported to native code.
	internal static IEditorExtensionSession Create(Assembly[] assemblies)
		=> CreateForTypes(assemblies.SelectMany(assembly => assembly.GetTypes()).Distinct().ToArray());

	internal static IEditorExtensionSession CreateForTypes(Type[] types)
	{
		var registry = new ExtensionRegistry();
		try
		{
			registry.callbacks.Add("hierarchy-context-menu", EditorGui.DrawHierarchyContextMenu);
			registry.callbacks.Add("editor-input", EditorGui.DrawEditorInput);
			foreach (Type type in types)
			{
				registry.drawers.Register(type);
				foreach (MethodInfo method in type.GetMethods(BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static | BindingFlags.DeclaredOnly))
				{
					MenuItemAttribute? menu = method.GetCustomAttribute<MenuItemAttribute>();
					if (menu == null) continue;
					if (method.ReturnType != typeof(void) || method.GetParameters().Length != 0 || method.ContainsGenericParameters)
						throw new InvalidOperationException($"Menu method '{type.FullName}.{method.Name}' must be a static void method without parameters.");
					registry.Add(new() { Id = "menu:" + menu.Path, Kind = EditorExtensionKind.Menu, Path = menu.Path, Target = "", Title = "" },
						(Action)method.CreateDelegate(typeof(Action)));
				}
				if (type.IsAbstract || type.ContainsGenericParameters) continue;
				CustomEditorAttribute? customEditor = type.GetCustomAttribute<CustomEditorAttribute>(inherit: false);
				if (customEditor != null && !typeof(Inspector).IsAssignableFrom(type))
					throw new InvalidOperationException($"CustomEditor '{type.FullName}' must derive from Inspector.");
				if (typeof(EditorWindow).IsAssignableFrom(type))
				{
					EditorWindowMenuAttribute? menu = type.GetCustomAttribute<EditorWindowMenuAttribute>();
					if (menu == null) continue;
					var window = (EditorWindow)Activator.CreateInstance(type)!;
					registry.Add(new() { Id = "window:" + type.FullName, Kind = EditorExtensionKind.Window, Path = menu.Path, Target = "", Title = window.Title }, window.OnGUI);
				}
			}
			registry.AddInspectors(types);
			return registry;
		}
		catch { registry.Dispose(); throw; }
	}

	private void AddInspectors(Type[] types)
	{
		var registrations = types.Where(type => !type.IsAbstract && !type.ContainsGenericParameters && typeof(Inspector).IsAssignableFrom(type))
			.Select(type => (Inspector: type, Declaration: type.GetCustomAttribute<CustomEditorAttribute>(inherit: false),
				Builtin: type.GetCustomAttribute<BuiltinEditorAttribute>(inherit: false) != null,
				CanEditMultipleObjects: type.GetCustomAttribute<CanEditMultipleObjectsAttribute>(inherit: false) != null))
			.Where(item => item.Declaration != null).ToArray();
		var editorRegistrations = registrations
			.Select(item => new InspectorRegistration(item.Inspector, item.Declaration!, item.Builtin,
				item.CanEditMultipleObjects)).ToArray();
		var targets = registrations.Select(item => item.Declaration!.InspectedType)
			.Concat(types).Concat(typeof(Component).Assembly.GetTypes()).Concat(new[] { typeof(TextureImporter), typeof(ModelImporter) })
			.Where(type => !type.IsAbstract && !type.ContainsGenericParameters && InspectorTargetMatching.Supports(type))
			.Where(type => !typeof(Texture).IsAssignableFrom(type) || type == typeof(Texture2D)).Distinct();
		foreach (Type actual in targets.OrderBy(type => type.FullName, StringComparer.Ordinal))
		{
			// Prefer the most specific target; project Inspectors win ties with built-ins.
			Type? selected = InspectorTargetMatching.Select(actual, editorRegistrations);
			Type? selectedMulti = InspectorTargetMatching.Select(actual, editorRegistrations, multiEdit: true);
			if (selected == typeof(DefaultComponentInspector) &&
			    actual == typeof(SkinnedMeshRendererComponent))
			{
				selected = null;
				selectedMulti = null;
			}
			if (selected == typeof(DefaultComponentInspector) &&
			    typeof(Behaviour).IsAssignableFrom(actual) && BehaviourRegistry.identityAvailable != null &&
			    !BehaviourRegistry.identityAvailable(actual))
				continue;
			if (selected == null) continue;
			string target = InspectorTargetMatching.Identity(actual);
			var inspector = (Inspector)Activator.CreateInstance(selected)!;
			inspector.TargetType = actual;
			inspectors.Add(inspector);
			Inspector? multiInspector = null;
			if (selectedMulti != null)
			{
				if (selectedMulti == selected)
				{
					multiInspector = inspector;
				}
				else
				{
					multiInspector = (Inspector)Activator.CreateInstance(selectedMulti)!;
					multiInspector.TargetType = actual;
					inspectors.Add(multiInspector);
				}
			}
			if (!inspectorTypes.TryAdd("inspector:" + target, (selected, selectedMulti, actual)))
				throw new InvalidOperationException($"Duplicate editor target identity '{target}'.");
			Add(new()
			{
				Id = "inspector:" + target,
				Kind = EditorExtensionKind.Inspector,
				Path = "",
				Target = target,
				Title = "",
				CanEditMultipleObjects = selectedMulti != null
			},
				() => InvokeInspector(inspector, multiInspector, current => current.OnInspectorGUI()));
			callbacks.Add("inspector-actions:" + target,
				() => InvokeInspector(inspector, multiInspector, current => current.OnTransformActionsGUI()));
			callbacks.Add("inspector-header:" + target,
				() => InvokeInspector(inspector, multiInspector, current => current.OnGameObjectHeaderGUI()));
			callbacks.Add("inspector-component-header:" + target,
				() => InvokeInspector(inspector, multiInspector, current => current.OnComponentHeaderGUI()));
			callbacks.Add("inspector-component-context-menu:" + target,
				() => InvokeInspector(inspector, multiInspector, current => current.OnComponentContextMenuGUI()));
		}
	}

	private void Add(EditorExtensionInfo descriptor, Action callback)
	{
		if (descriptor.Kind != EditorExtensionKind.Inspector && (string.IsNullOrWhiteSpace(descriptor.Path) ||
		    descriptor.Path.Split('/').Any(segment => string.IsNullOrWhiteSpace(segment))))
			throw new InvalidOperationException("Editor menu path contains an empty segment.");
		if (descriptor.Kind == EditorExtensionKind.Inspector && string.IsNullOrWhiteSpace(descriptor.Target))
			throw new InvalidOperationException("Inspector target identity is empty.");
		if (!callbacks.TryAdd(descriptor.Id, callback)) throw new InvalidOperationException($"Duplicate editor extension '{descriptor.Id}'.");
		descriptors.Add(descriptor);
	}

	public EditorExtensionInfo[] Describe() => descriptors.Where(descriptor => !disabled.Contains(descriptor.Id)).ToArray();

	public bool Invoke(string id)
	{
		if (disabled.Contains(id) || !callbacks.TryGetValue(id, out Action? callback)) return false;
		try
		{
			EditorApi.Begin();
			callback();
			return true;
		}
		catch (Exception error)
		{
			disabled.Add(id);
			Debug.LogError($"编辑器扩展 '{id}' 已停用：{error}");
			return false;
		}
		finally { EditorApi.End(); }
	}

	public EditorPreviewResult Preview(string id, ulong instance, EditorPreviewPhase phase, Rect rect)
	{
		if (instance == 0) throw new ArgumentOutOfRangeException(nameof(instance));
		if (phase != EditorPreviewPhase.Release && failedPreviews.Contains(instance))
			return new() { Diagnostic = $"Preview '{id}' is disabled for this target after an exception.", Info = string.Empty };
		try
		{
			EditorApi.Begin();
			if (phase == EditorPreviewPhase.Release)
			{
				EditorApi.EnsureRuntimeScope();
				ReleasePreview(instance);
				failedPreviews.Remove(instance);
				return new() { Success = true, Info = string.Empty, Diagnostic = string.Empty };
			}
			if (!inspectorTypes.TryGetValue(id, out var types))
				return new() { Success = true, Info = string.Empty, Diagnostic = string.Empty };
			Type previewInspectorType = ResolvePreviewInspectorType(types);
			if (previews.TryGetValue(instance, out var existingEntry))
			{
				if (existingEntry.Id != id)
					throw new InvalidOperationException("Preview instance cannot change its registered target type.");
				if (existingEntry.Value.GetType() != previewInspectorType)
					ReleasePreview(instance);
			}
			if (!previews.TryGetValue(instance, out var entry))
			{
				var value = (Inspector)Activator.CreateInstance(previewInspectorType)!;
				value.TargetType = types.Target;
				entry = (id, value);
				previews.Add(instance, entry);
				PreviewLifetime.Current = value.PreviewLifetime;
				value.SerializedObject = CreateSerializedObject(value);
				EditorApi.EnsureRuntimeScope();
				value.OnEnable();
			}
			if (entry.Id != id) throw new InvalidOperationException("Preview instance cannot change its registered target type.");
			Inspector inspector = entry.Value;
			PreviewLifetime.Current = inspector.PreviewLifetime;
			if (phase != EditorPreviewPhase.Inspector) EditorApi.EnsureRuntimeScope();
			inspector.SerializedObject = CreateSerializedObject(inspector);
			try
			{
				if (phase == EditorPreviewPhase.Inspector) { inspector.OnInspectorGUI(); inspector.SynchronizeTarget(); }
				bool hasPreview = inspector.HasPreviewGUI();
				if (hasPreview && phase == EditorPreviewPhase.Settings) inspector.OnPreviewSettings();
				if (hasPreview && phase == EditorPreviewPhase.Draw) inspector.OnInteractivePreviewGUI(rect);
				return new() { Success = true, HasPreview = hasPreview, ConstantRepaint = hasPreview && inspector.RequiresConstantRepaint(),
					Info = hasPreview ? inspector.GetInfoString() ?? string.Empty : string.Empty, Diagnostic = string.Empty };
			}
			finally { inspector.ReleaseTarget(); }
		}
		catch (Exception error)
		{
			failedPreviews.Add(instance);
			try { ReleasePreview(instance); } catch (Exception cleanup) { error = new AggregateException(error, cleanup); }
			return new() { Info = string.Empty, Diagnostic = $"Preview '{id}' ({instance}) failed: {error}" };
		}
		finally { PreviewLifetime.Current = null; EditorApi.End(); }
	}

	private void ReleasePreview(ulong instance)
	{
		if (!previews.Remove(instance, out var entry)) return;
		PreviewLifetime.Current = entry.Value.PreviewLifetime;
		try { entry.Value.OnDisable(); }
		finally { entry.Value.PreviewLifetime.Valid = false; entry.Value.ReleaseTarget(); PreviewLifetime.Current = null; }
	}

	public void Dispose()
	{
		foreach (ulong instance in previews.Keys.ToArray())
		{
			try { ReleasePreview(instance); }
			catch (Exception error) { System.Diagnostics.Trace.TraceError($"Preview cleanup failed: {error}"); }
		}
		inspectorTypes.Clear();
		failedPreviews.Clear();
		callbacks.Clear();
		descriptors.Clear();
		inspectors.Clear();
		disabled.Clear();
	}
}
