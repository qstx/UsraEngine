#pragma once

#include <Core/Containers.hpp>
#include <Core/Result.hpp>
#include <Core/Types.hpp>
#include <filesystem>

namespace Ursa::Developer
{
struct MeshMigrationOptions
{
	std::filesystem::path project;
	std::filesystem::path engineAssets;
	bool dryRun = false;
};

struct MeshMigrationReport
{
	UInt32 documents = 0;
	String backupRoot;
	bool dryRun = false;
};

class MeshMigrationService final
{
public:
	static Result<MeshMigrationReport> Run(const MeshMigrationOptions& options);
};
} // namespace Ursa::Developer
