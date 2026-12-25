#include <Commands/MeshMigrationService.hpp>
#include <Core/Log.hpp>
#include <Core/StringInterop.hpp>
#include <filesystem>
#include <iostream>

int main(int count, char** values)
{
	using namespace Ursa;
	using namespace Ursa::Developer;
	Log::ConfigureConsoleEncoding();
	MeshMigrationOptions options;
	options.engineAssets = std::filesystem::u8path(URSA_MESH_MIGRATION_ENGINE_ASSETS);
	for (int index = 1; index < count; ++index)
	{
		const String option = values[index];
		if (option == "--project" && index + 1 < count)
		{
			options.project = std::filesystem::u8path(values[++index]);
		}
		else if (option == "--engine" && index + 1 < count)
		{
			options.engineAssets = std::filesystem::u8path(values[++index]);
		}
		else if (option == "--dry-run")
		{
			options.dryRun = true;
		}
		else
		{
			std::cerr << "Usage: UrsaMeshMigrate --project <project> [--engine <Engine/Assets>] [--dry-run]\n";
			return 2;
		}
	}
	if (options.project.empty())
	{
		std::cerr << "--project is required\n";
		return 2;
	}
	auto migrated = MeshMigrationService::Run(options);
	if (!migrated)
	{
		std::cerr << ToStdString(migrated.error) << '\n';
		return 1;
	}
	std::cout << (migrated.value.dryRun ? "Validated " : "Migrated ") << migrated.value.documents << " documents\n";
	if (!migrated.value.backupRoot.empty())
	{
		std::cout << "Backup: " << ToStdString(migrated.value.backupRoot) << '\n';
	}
	return 0;
}
