using System;
using System.Collections.Generic;
using System.Reflection;

namespace Ursa.Editor;

[AttributeUsage(AttributeTargets.Class, AllowMultiple = true, Inherited = false)]
public sealed class CustomPropertyDrawerAttribute(Type target) : Attribute
{
	public Type Target { get; } = target;
}

public abstract class PropertyDrawer
{
	public FieldInfo FieldInfo { get; internal set; } = null!;
	public Attribute? Attribute { get; internal set; }
	public abstract void OnGUI(SerializedProperty property, string label);
}

// Owned by the extension session, never by the shared runtime or a static Type cache.
internal sealed class PropertyDrawers
{
	private readonly Dictionary<Type, Type> registrations = new();
	private readonly HashSet<(SerializedObject, string)> active = new();

	internal void Register(Type drawer)
	{
		foreach (var declaration in drawer.GetCustomAttributes<CustomPropertyDrawerAttribute>(false))
		{
			if (drawer.IsAbstract || drawer.ContainsGenericParameters || !typeof(PropertyDrawer).IsAssignableFrom(drawer) ||
			    drawer.GetConstructor(Type.EmptyTypes) == null)
				throw new InvalidOperationException($"Invalid PropertyDrawer: {drawer.FullName}");
			if (!registrations.TryAdd(declaration.Target, drawer))
				throw new InvalidOperationException($"Duplicate drawer for {declaration.Target.FullName}.");
		}
	}

	internal PropertyDrawer? Resolve(FieldInfo field, Type valueType)
	{
		foreach (var attribute in field.GetCustomAttributes(false))
			if (registrations.TryGetValue(attribute.GetType(), out Type? decorated))
				return Create(decorated, field, (Attribute)attribute);
		return registrations.TryGetValue(valueType, out Type? drawer) ? Create(drawer, field, null) : null;
	}

	private static PropertyDrawer Create(Type drawerType, FieldInfo field, Attribute? attribute)
	{
		var drawer = (PropertyDrawer)Activator.CreateInstance(drawerType)!;
		drawer.FieldInfo = field;
		drawer.Attribute = attribute;
		return drawer;
	}

	internal bool Draw(Type? target, SerializedProperty property, string caption)
	{
		if (target == null || registrations.Count == 0) return false;
		var key = (property.SerializedObject, property.PropertyPath);
		if (!active.Add(key)) return false; // A drawer may intentionally call PropertyField to draw the default control.
		try
		{
			FieldInfo? field = null;
			string[] parts = property.PropertyPath.Split('.');
			for (int i = 0; i < parts.Length; ++i)
			{
				if (target.IsArray || (target.IsGenericType && target.GetGenericTypeDefinition() == typeof(List<>)))
				{
					if (parts[i] != "Array" || ++i >= parts.Length) return false;
					target = target.IsArray ? target.GetElementType()! : target.GetGenericArguments()[0];
					continue;
				}
				field = null;
				for (Type? current = target; current != null && field == null; current = current.BaseType)
					field = current.GetField(parts[i], BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.DeclaredOnly);
				if (field == null) return false;
				target = field.FieldType;
			}
			if (field == null || property.IsArray) return false;
			var drawer = Resolve(field, target);
			if (drawer == null) return false;
			drawer.OnGUI(property, caption);
			return true;
		}
		finally { active.Remove(key); }
	}
}
