using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Text;

namespace Ursa;

internal static class ScriptFieldInspectorMetadata
{
	internal static IReadOnlyDictionary<string, object> Describe(string fieldName,
		IEnumerable<(string Name, object?[] Arguments)> attributes)
	{
		var metadata = new Dictionary<string, object>(StringComparer.Ordinal) { ["DisplayName"] = DisplayName(fieldName) };
		foreach ((string name, object?[] args) in attributes)
		{
			switch (name)
			{
				case "Ursa.HideInInspectorAttribute": metadata["Hidden"] = true; break;
				case "Ursa.HeaderAttribute" when args is [string header]: metadata["Header"] = header; break;
				case "Ursa.TooltipAttribute" when args is [string tooltip]: metadata["Tooltip"] = tooltip; break;
				case "Ursa.SpaceAttribute" when args is [float space] && float.IsFinite(space) && space >= 0:
					metadata["Space"] = space;
					break;
				case "Ursa.RangeAttribute" when args is [float lower, float upper] &&
					float.IsFinite(lower) && float.IsFinite(upper) && lower <= upper:
					metadata["Minimum"] = lower;
					metadata["Maximum"] = upper;
					break;
				case "Ursa.MinAttribute" when args is [float min] && float.IsFinite(min):
					metadata.TryAdd("Minimum", min); // Range takes precedence regardless of attribute order.
					break;
				case "Ursa.TextAreaAttribute" when args is [int minLines, int maxLines] &&
					minLines >= 1 && maxLines >= minLines:
					metadata["TextAreaMinLines"] = minLines;
					metadata["TextAreaMaxLines"] = maxLines;
					break;
				case "Ursa.ColorUsageAttribute" when args is [bool alpha, bool hdr]:
					metadata["ColorAlpha"] = alpha;
					metadata["HDR"] = hdr;
					break;
			}
		}
		return new ReadOnlyDictionary<string, object>(metadata);
	}

	internal static string DisplayName(string fieldName)
	{
		string text = fieldName.StartsWith("m_", StringComparison.Ordinal) ? fieldName[2..] : fieldName;
		var label = new StringBuilder(text.Length);
		for (int i = 0; i < text.Length; ++i)
		{
			char current = text[i];
			if (current == '_')
			{
				if (label.Length != 0 && label[^1] != ' ') label.Append(' ');
				continue;
			}
			if (i > 0 && label.Length != 0 && label[^1] != ' ' && char.IsUpper(current) &&
				(char.IsLower(text[i - 1]) || char.IsDigit(text[i - 1]) ||
				 (char.IsUpper(text[i - 1]) && i + 1 < text.Length && char.IsLower(text[i + 1]))))
				label.Append(' ');
			label.Append(label.Length == 0 || label[^1] == ' ' ? char.ToUpperInvariant(current) : current);
		}
		string result = label.ToString().TrimEnd();
		return result.Length == 0 ? fieldName : result;
	}
}
