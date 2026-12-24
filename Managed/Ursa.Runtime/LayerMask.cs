using System;

namespace Ursa;

public readonly record struct LayerMask(int Value)
{
	internal const int Count = 32;
	public static LayerMask None => default;
	public static LayerMask All => new(Physics.AllLayers);

	public static LayerMask FromLayer(int layer)
	{
		if (layer < 0 || layer >= Count) throw new ArgumentOutOfRangeException(nameof(layer));
		return new(1 << layer);
	}

	public static LayerMask GetMask(params ReadOnlySpan<int> layers)
	{
		int mask = 0;
		foreach (int layer in layers) mask |= FromLayer(layer).Value;
		return new(mask);
	}

	public bool Contains(int layer) => layer >= 0 && layer < Count && (Value & (1 << layer)) != 0;

	public static implicit operator int(LayerMask mask) => mask.Value;
	public static implicit operator LayerMask(int value) => new(value);
}

public static partial class Physics
{
	public const int AllLayers = -1;
	public const int IgnoreRaycastLayer = 1 << 2;
	public const int DefaultRaycastLayers = AllLayers & ~IgnoreRaycastLayer;
}
