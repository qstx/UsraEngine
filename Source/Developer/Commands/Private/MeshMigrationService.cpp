#include <Commands/MeshMigrationService.hpp>
#include <Assets/MeshComponentMigration.hpp>
#include <Assets/ModelImporter.hpp>
#include <Workspace/ProjectWorkspace.hpp>
#include <Core/StringInterop.hpp>
#include <utility>

namespace Ursa::Developer
{
Result<MeshMigrationReport> MeshMigrationService::Run(const MeshMigrationOptions& options)
{
	auto workspace = Editor::ProjectWorkspace::Open(
	    std::filesystem::absolute(options.project),
	    Vector<ResourceMount>{{engineScheme, std::filesystem::absolute(options.engineAssets), MountAccess::ReadOnly}});
	if (!workspace)
	{
		return Result<MeshMigrationReport>::Failure(workspace.error);
	}
	auto* database = workspace.value->Database();
	if (!database)
	{
		return Result<MeshMigrationReport>::Failure("Project AssetDatabase is unavailable");
	}
	for (const auto& asset : database->Assets())
	{
		const auto extension = PathFromUrsaString(asset.path.relative).extension();
		if (extension == ".fbx" || extension == ".obj")
		{
			auto settings = Editor::ModelImporter::Settings(*database, asset.path);
			if (!settings)
			{
				return Result<MeshMigrationReport>::Failure(settings.error);
			}
			auto imported = Editor::ModelImporter::Import(*database, asset.path, settings.value);
			if (!imported)
			{
				return Result<MeshMigrationReport>::Failure(imported.error);
			}
		}
	}
	auto& files = workspace.value->Index().Filesystem();
	auto resources = ResourceSession::Open(files, workspace.value->AssetResolver());
	if (!resources)
	{
		return Result<MeshMigrationReport>::Failure(resources.error);
	}
	auto migrated = Editor::MeshComponentMigration::Migrate(files, *resources.value, options.dryRun);
	if (!migrated)
	{
		return Result<MeshMigrationReport>::Failure(migrated.error);
	}
	MeshMigrationReport report;
	report.documents = migrated.value.documents;
	report.backupRoot = std::move(migrated.value.backupRoot);
	report.dryRun = options.dryRun;
	return Result<MeshMigrationReport>::Success(std::move(report));
}
} // namespace Ursa::Developer
