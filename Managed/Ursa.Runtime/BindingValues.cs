using Ursa.Bindings;

namespace Ursa;

[WireValue]
internal struct LocalTransformValue
{
	public Vector3 Position;
	public Quaternion Rotation;
	public Vector3 Scale;
}

[WireValue]
internal struct CameraProjection
{
	public float VerticalFovRadians;
	public float NearPlane;
	public float FarPlane;
	public bool Orthographic;
	public float OrthographicSize;
}

[WireValue]
internal struct DirectionalLightShadowSettings
{
	public bool CastsShadows;
	public float Strength;
	public float Bias;
	public float NormalBias;
	public bool SoftShadows;
}

[WireValue]
internal struct RendererShadowSettings
{
	public bool CastShadows;
	public bool ReceiveShadows;
}

[WireValue]
internal struct InputState
{
	public ulong Keys;
	public ulong Pressed;
	public ulong Released;
	public uint Buttons;
	public uint ButtonsPressed;
	public uint ButtonsReleased;
	public Vector2 Position;
	public Vector2 Delta;
	public Vector2 Scroll;
	public bool Focused;
	public bool Locked;
}

[WireValue]
internal struct TimeState
{
	public float DeltaTime;
	public float FixedDeltaTime;
	public double ElapsedTime;
	public double FixedElapsedTime;
	public ulong FrameCount;
	public float TimeScale;
	public float UnscaledDeltaTime;
	public double UnscaledTime;
}

[WireValue]
internal struct NativeAssetReference
{
	public string Guid;
	public ulong LocalFileId;
	internal static NativeAssetReference From(AssetReference value) => new() { Guid = value.Guid, LocalFileId = value.LocalFileId };
	internal AssetReference ToManaged() => new(Guid, LocalFileId);
}

[WireValue]
internal struct MaterialParametersValue
{
	public Color BaseColor;
	public Color Emissive;
	public float Metallic;
	public float Roughness;
	public float NormalScale;
	public float OcclusionStrength;
	public float AlphaCutoff;
	public AlphaMode AlphaMode;
}

[WireValue]
internal struct ComputeThreadGroupSize
{
	public uint X;
	public uint Y;
	public uint Z;
}
