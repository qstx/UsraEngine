#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Ursa::Developer::Packaging
{
enum class EngineInputKind
{
	Source,
	Generated
};

struct EngineInput
{
	std::filesystem::path directory;
	EngineInputKind kind = EngineInputKind::Source;
};

struct PackageOptions
{
	std::vector<EngineInput> engineInputs;
	std::filesystem::path projectDirectory;
	std::filesystem::path projectRoot;
	std::string contentTarget = "WindowsVulkan";
	std::filesystem::path libraryDirectory;
	std::filesystem::path output;
	std::filesystem::path looseOutput;
	std::optional<std::string> configuration;
};

enum class PackageStatus
{
	Succeeded,
	InvalidArguments,
	Failed
};

struct PackageResult
{
	PackageStatus status = PackageStatus::Failed;
	std::string message;
};

PackageResult BuildPackage(const PackageOptions& options);
} // namespace Ursa::Developer::Packaging
