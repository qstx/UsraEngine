#include <Core/Types.hpp>
#include <Math/Quat.hpp>
#include <cmath>

namespace Ursa
{
Quat Quat::FromAxisAngle(Vec3 axis, Ursa::Float32 radians)
{
	const Vec3 unit = Normalized(axis);
	const Ursa::Float32 half = radians * 0.5f;
	const Ursa::Float32 sine = std::sin(half);
	return {unit.x * sine, unit.y * sine, unit.z * sine, std::cos(half)};
}

Quat Quat::UnitRotation() const
{
	const Float32 length = std::sqrt(x * x + y * y + z * z + w * w);
	if (length <= 0.000001f)
	{
		return {};
	}
	return {x / length, y / length, z / length, w / length};
}

Quat operator*(Quat left, Quat right)
{
	return {left.w * right.x + left.x * right.w + left.y * right.z - left.z * right.y,
	        left.w * right.y - left.x * right.z + left.y * right.w + left.z * right.x,
	        left.w * right.z + left.x * right.y - left.y * right.x + left.z * right.w,
	        left.w * right.w - left.x * right.x - left.y * right.y - left.z * right.z};
}
} // namespace Ursa
