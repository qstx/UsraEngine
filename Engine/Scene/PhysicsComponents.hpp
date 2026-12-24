#pragma once

#include <Scene/Component.hpp>
#include <Math/Vec3.hpp>

namespace Ursa
{
class RigidbodyComponent final : public Component
{
public:
	String SerializationType() const override
	{
		return "ursa.Rigidbody";
	}

	const char* UniquenessGroup() const override
	{
		return "Rigidbody";
	}

	Result<void> Serialize(ArchiveWriter& writer) const override;
	Result<void> Deserialize(const ArchiveReader& reader, SerializationContext& context) override;

	Float32 Mass() const
	{
		return mass;
	}

	Result<void> SetMass(Float32 value);

	Vec3 LinearVelocity() const
	{
		return linearVelocity;
	}

	Result<void> SetLinearVelocity(Vec3 value);
	bool useGravity = true;

private:
	Float32 mass = 1;
	Vec3 linearVelocity{};
};

class ColliderComponent : public Component
{
public:
	bool isTrigger = false;

	const char* UniquenessGroup() const override
	{
		return "Collider";
	}
};

class BoxColliderComponent final : public ColliderComponent
{
public:
	String SerializationType() const override
	{
		return "ursa.BoxCollider";
	}

	Result<void> Serialize(ArchiveWriter& writer) const override;
	Result<void> Deserialize(const ArchiveReader& reader, SerializationContext& context) override;

	Vec3 Size() const
	{
		return size;
	}

	Result<void> SetSize(Vec3 value);

private:
	Vec3 size{1, 1, 1};
};

class SphereColliderComponent final : public ColliderComponent
{
public:
	String SerializationType() const override
	{
		return "ursa.SphereCollider";
	}

	Result<void> Serialize(ArchiveWriter& writer) const override;
	Result<void> Deserialize(const ArchiveReader& reader, SerializationContext& context) override;

	Float32 Radius() const
	{
		return radius;
	}

	Result<void> SetRadius(Float32 value);

private:
	Float32 radius = 0.5f;
};
} // namespace Ursa
