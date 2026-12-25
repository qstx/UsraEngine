#pragma once

#include <Core/Containers.hpp>
#include <Core/Result.hpp>
#include <Core/Types.hpp>
#include <filesystem>

namespace Ursa::Developer
{
struct AssetMigrationOptions
{
	std::filesystem::path assetsDirectory;
	std::filesystem::path libraryDirectory;
	String restoreBackup;
};

enum class AssetMigrationAction
{
	Restored,
	Migrated
};

struct AssetMigrationReport
{
	AssetMigrationAction action = AssetMigrationAction::Migrated;
	UInt32 seededGuids = 0;
	UInt32 convertedReferences = 0;
	String backupRoot;
};

class AssetMigrationService final
{
public:
	static Result<AssetMigrationReport> Run(const AssetMigrationOptions& options);
};
} // namespace Ursa::Developer
