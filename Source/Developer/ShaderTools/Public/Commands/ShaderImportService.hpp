#pragma once

#include <Core/Containers.hpp>
#include <Core/Result.hpp>
#include <Core/Types.hpp>
#include <filesystem>

namespace Ursa::Developer
{
struct ShaderImportOptions
{
	std::filesystem::path sourceRoot;
	std::filesystem::path outputRoot;
	std::filesystem::path cacheRoot;
	std::filesystem::path dxc;
	std::filesystem::path spirvValidator;
	std::filesystem::path spirvCross;
	std::filesystem::path managedRoot;
	String configuration;
};

enum class ShaderImportOutcome
{
	Current,
	Prepared
};

struct ShaderImportReport
{
	ShaderImportOutcome outcome = ShaderImportOutcome::Current;
	Size shaderAssetCount = 0;
};

class ShaderImportService final
{
public:
	static Result<ShaderImportReport> Run(const ShaderImportOptions& options);
};
} // namespace Ursa::Developer
