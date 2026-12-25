#include <Scene/CharacterControllerComponent.hpp>
#include <Scene/Scene.hpp>
#include <cmath>

namespace Ursa
{
Result<void> CharacterControllerComponent::SetSettings(CharacterSettings value)
{
	if (!std::isfinite(value.height) || !std::isfinite(value.radius) || !std::isfinite(value.stepOffset) ||
	    !std::isfinite(value.slopeLimit) || value.radius <= 0 || value.height <= 2 * value.radius ||
	    value.stepOffset < 0 || value.stepOffset > value.height || value.slopeLimit < 1 || value.slopeLimit >= 90)
	{
		return Result<void>::Failure(
		    "Character requires height > diameter > 0, step in [0, height] and slope in [1, 90)");
	}
	settings = value;
	grounded = false;
	return {};
}

Result<UInt32> CharacterControllerComponent::Move(Vec3 displacement)
{
	auto* worldScene = TryGetScene();
	if (!worldScene || !worldScene->IsComponentActive(Id()).value || !std::isfinite(displacement.x) ||
	    !std::isfinite(displacement.y) || !std::isfinite(displacement.z))
	{
		return Result<UInt32>::Failure("Move requires an active character and finite displacement");
	}
	auto moved = worldScene->MoveCharacter(*this, displacement);
	if (moved)
	{
		grounded = (moved.value & below) != 0;
	}
	return moved;
}

Result<void> CharacterControllerComponent::Serialize(ArchiveWriter& writer) const
{
	auto result = writer.Write("height", Float64(settings.height));
	if (result)
	{
		result = writer.Write("radius", Float64(settings.radius));
	}
	if (result)
	{
		result = writer.Write("stepOffset", Float64(settings.stepOffset));
	}
	return result ? writer.Write("slopeLimit", Float64(settings.slopeLimit)) : result;
}

Result<void> CharacterControllerComponent::Deserialize(const ArchiveReader& reader, SerializationContext&)
{
	const auto height = reader.Number("height");
	const auto radius = reader.Number("radius");
	const auto step = reader.Number("stepOffset");
	const auto slope = reader.Number("slopeLimit");
	if (!height || !radius || !step || !slope)
	{
		return Result<void>::Failure("Incomplete character controller settings");
	}
	return SetSettings({Float32(height.value), Float32(radius.value), Float32(step.value), Float32(slope.value)});
}
} // namespace Ursa
