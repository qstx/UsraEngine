#include <Commands/AssetMigrationService.hpp>
#include <Assets/AssetDatabase.hpp>
#include <Assets/AssetProjectMigrator.hpp>
#include <Vfs/DirectoryFileProvider.hpp>
#include <utility>

namespace Ursa::Developer
{
Result<AssetMigrationReport> AssetMigrationService::Run(const AssetMigrationOptions& options)
{
	VirtualFileSystem filesystem;
	auto mountedAssets = filesystem.Mount(projectScheme, options.assetsDirectory, MountAccess::ReadWrite);
	if (!mountedAssets)
	{
		return Result<AssetMigrationReport>::Failure(mountedAssets.error);
	}
	auto libraryProvider = DirectoryFileProvider::Open(options.libraryDirectory, true);
	if (!libraryProvider)
	{
		return Result<AssetMigrationReport>::Failure(libraryProvider.error);
	}
	auto mountedLibrary =
	    filesystem.MountProvider(editorLibraryScheme, std::move(libraryProvider.value), MountAccess::ReadWrite);
	if (!mountedLibrary)
	{
		return Result<AssetMigrationReport>::Failure(mountedLibrary.error);
	}
	auto database = Editor::AssetDatabase::Open(filesystem);
	if (!database)
	{
		return Result<AssetMigrationReport>::Failure(database.error);
	}
	auto refreshed = database.value->Refresh();
	if (!refreshed)
	{
		return Result<AssetMigrationReport>::Failure(refreshed.error);
	}
	if (!options.restoreBackup.empty())
	{
		auto restored = Editor::AssetProjectMigrator::Restore(filesystem, options.restoreBackup);
		if (!restored)
		{
			return Result<AssetMigrationReport>::Failure(restored.error);
		}
		refreshed = database.value->Refresh();
		if (!refreshed)
		{
			return Result<AssetMigrationReport>::Failure(refreshed.error);
		}
		AssetMigrationReport report;
		report.action = AssetMigrationAction::Restored;
		report.backupRoot = options.restoreBackup;
		return Result<AssetMigrationReport>::Success(std::move(report));
	}
	auto migrated = Editor::AssetProjectMigrator::Migrate(*database.value);
	if (!migrated)
	{
		return Result<AssetMigrationReport>::Failure(migrated.error);
	}
	AssetMigrationReport report;
	report.seededGuids = migrated.value.seededGuids;
	report.convertedReferences = migrated.value.convertedReferences;
	report.backupRoot = std::move(migrated.value.backupRoot);
	return Result<AssetMigrationReport>::Success(std::move(report));
}
} // namespace Ursa::Developer
