#include <Commands/AssetMigrationService.hpp>
#include <Core/StringInterop.hpp>
#include <iostream>
#include <utility>

namespace
{
Ursa::Result<Ursa::Developer::AssetMigrationOptions> ParseOptions(int count, char** values)
{
	Ursa::Developer::AssetMigrationOptions options;
	for (int index = 1; index < count; ++index)
	{
		const std::string argument = values[index];
		if ((argument == "--assets" || argument == "--library" || argument == "--restore") && index + 1 >= count)
		{
			return Ursa::Result<Ursa::Developer::AssetMigrationOptions>::Failure("Missing value after " +
			                                                                     Ursa::ToUrsaString(argument));
		}
		if (argument == "--assets")
		{
			options.assetsDirectory = std::filesystem::u8path(values[++index]);
		}
		else if (argument == "--library")
		{
			options.libraryDirectory = std::filesystem::u8path(values[++index]);
		}
		else if (argument == "--restore")
		{
			options.restoreBackup = Ursa::ToUrsaString(values[++index]);
		}
		else
		{
			return Ursa::Result<Ursa::Developer::AssetMigrationOptions>::Failure("Unknown option: " +
			                                                                     Ursa::ToUrsaString(argument));
		}
	}
	if (options.assetsDirectory.empty() || options.libraryDirectory.empty())
	{
		return Ursa::Result<Ursa::Developer::AssetMigrationOptions>::Failure(
		    "Usage: UrsaAssetMigrate --assets <Assets directory> --library <Library directory> [--restore "
		    "lib:Migrations/<id>]");
	}
	return Ursa::Result<Ursa::Developer::AssetMigrationOptions>::Success(std::move(options));
}
} // namespace

int main(int count, char** values)
{
	using namespace Ursa;
	using namespace Ursa::Developer;
	auto options = ParseOptions(count, values);
	if (!options)
	{
		std::cerr << ToStdString(options.error) << std::endl;
		return 2;
	}
	auto migrated = AssetMigrationService::Run(options.value);
	if (!migrated)
	{
		std::cerr << ToStdString(migrated.error) << std::endl;
		return 1;
	}
	if (migrated.value.action == AssetMigrationAction::Restored)
	{
		std::cout << "Restored asset migration from " << ToStdString(migrated.value.backupRoot) << std::endl;
	}
	else
	{
		std::cout << "Seeded " << migrated.value.seededGuids << " GUIDs and converted "
		          << migrated.value.convertedReferences
		          << " references. Backup: " << ToStdString(migrated.value.backupRoot) << std::endl;
	}
	return 0;
}
