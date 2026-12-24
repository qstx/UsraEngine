namespace Ursa;

/// <summary>Opaque scene instance identity. Never persist across launches or use as an asset ID.</summary>
public readonly record struct InstanceId
{
	private readonly ulong session;
	private readonly uint index;
	private readonly uint generation;
	private readonly uint kind;
	private readonly bool transform;

	internal InstanceId(NativeHandle handle, bool transform = false)
	{
		session = handle.sessionId;
		index = handle.index;
		generation = handle.generation;
		kind = handle.kind;
		this.transform = transform;
	}

	public override string ToString() => $"{session}:{kind}:{index}:{generation}" + (transform ? ":Transform" : "");
}
