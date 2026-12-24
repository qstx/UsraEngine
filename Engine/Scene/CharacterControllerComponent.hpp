#pragma once

#include <Scene/Component.hpp>
#include <Math/Vec3.hpp>

namespace Ursa
{
struct CharacterSettings
{
	Float32 height = 1.8f;
	Float32 radius = 0.4f;
	Float32 stepOffset = 0.3f;
	Float32 slopeLimit = 45.f;
};

class CharacterControllerComponent final : public Component
{
public:
	static constexpr UInt32 sides = 1;
	static constexpr UInt32 above = 2;
	static constexpr UInt32 below = 4;

	String SerializationType() const override
	{
		return "ursa.CharacterController";
	}

	const char* UniquenessGroup() const override
	{
		return "Motion";
	}

	const CharacterSettings& Settings() const
	{
		return settings;
	}

	bool IsGrounded() const
	{
		return grounded;
	}

	Result<void> SetSettings(CharacterSettings value);
	Result<UInt32> Move(Vec3 displacement);
	Result<void> Serialize(ArchiveWriter& writer) const override;
	Result<void> Deserialize(const ArchiveReader& reader, SerializationContext& context) override;

private:
	CharacterSettings settings;
	bool grounded = false;
};
} // namespace Ursa
