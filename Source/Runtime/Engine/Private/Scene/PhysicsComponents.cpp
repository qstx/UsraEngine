#include <Scene/PhysicsComponents.hpp>
#include <Serialization/ArchiveFields.hpp>
#include <cmath>

namespace Ursa
{
namespace
{
bool Positive(Float32 value)
{
	return std::isfinite(value) && value > 0;
}
} // namespace

Result<void> RigidbodyComponent::SetMass(Float32 value)
{
	if (!Positive(value))
	{
		return Result<void>::Failure("Rigidbody mass must be positive and finite");
	}
	mass = value;
	return {};
}

Result<void> RigidbodyComponent::SetLinearVelocity(Vec3 value)
{
	if (!std::isfinite(value.x) || !std::isfinite(value.y) || !std::isfinite(value.z))
	{
		return Result<void>::Failure("Rigidbody velocity must be finite");
	}
	linearVelocity = value;
	return {};
}

Result<void> RigidbodyComponent::Serialize(ArchiveWriter& writer) const
{
	auto saved = writer.Write("mass", Float64(mass));
	return saved ? writer.Write("useGravity", useGravity) : saved;
}

Result<void> RigidbodyComponent::Deserialize(const ArchiveReader& reader, SerializationContext&)
{
	auto weight = reader.Number("mass");
	auto gravity = reader.Boolean("useGravity");
	if (!weight || !gravity)
	{
		return Result<void>::Failure(weight ? gravity.error : weight.error);
	}
	auto valid = SetMass(Float32(weight.value));
	if (valid)
	{
		useGravity = gravity.value;
		linearVelocity = {};
	}
	return valid;
}

Result<void> BoxColliderComponent::SetSize(Vec3 value)
{
	if (!Positive(value.x) || !Positive(value.y) || !Positive(value.z))
	{
		return Result<void>::Failure("Box collider dimensions must be positive and finite");
	}
	size = value;
	return {};
}

Result<void> BoxColliderComponent::Serialize(ArchiveWriter& writer) const
{
	auto saved = writer.Write("isTrigger", isTrigger);
	return saved ? WriteNumbers(writer, "size", {size.x, size.y, size.z}) : saved;
}

Result<void> BoxColliderComponent::Deserialize(const ArchiveReader& reader, SerializationContext&)
{
	auto trigger = reader.Boolean("isTrigger");
	if (!trigger)
	{
		return Result<void>::Failure(trigger.error);
	}
	isTrigger = trigger.value;
	auto values = ReadNumbers(reader, "size", 3);
	return values ? SetSize({values.value[0], values.value[1], values.value[2]}) : Result<void>::Failure(values.error);
}

Result<void> SphereColliderComponent::SetRadius(Float32 value)
{
	if (!Positive(value))
	{
		return Result<void>::Failure("Sphere collider radius must be positive and finite");
	}
	radius = value;
	return {};
}

Result<void> SphereColliderComponent::Serialize(ArchiveWriter& writer) const
{
	auto saved = writer.Write("isTrigger", isTrigger);
	return saved ? writer.Write("radius", Float64(radius)) : saved;
}

Result<void> SphereColliderComponent::Deserialize(const ArchiveReader& reader, SerializationContext&)
{
	auto trigger = reader.Boolean("isTrigger");
	if (!trigger)
	{
		return Result<void>::Failure(trigger.error);
	}
	isTrigger = trigger.value;
	auto value = reader.Number("radius");
	return value ? SetRadius(Float32(value.value)) : Result<void>::Failure(value.error);
}
} // namespace Ursa
