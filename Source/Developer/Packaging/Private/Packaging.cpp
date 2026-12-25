#include <Packaging/Packaging.hpp>

#include <Core/StringInterop.hpp>
#include <Serialization/ResourceFile.hpp>
#include <Vfs/BuildResourceManifest.hpp>
#include <Vfs/DirectoryFileProvider.hpp>
#include <Vfs/MemoryFileProvider.hpp>
#include <Vfs/PakArchive.hpp>
#include <Vfs/PakBuilder.hpp>
#include <algorithm>
#include <exception>
#include <iomanip>
#include <memory>
#include <nlohmann/json.hpp>
#include <sstream>
#include <system_error>
#include <utility>

#if defined(URSA_HAS_EDITOR_ASSET_PIPELINE)
#include <Assets/AssetDatabase.hpp>
#include <Assets/AssetImportPipeline.hpp>
#include <Assets/ScriptBuildService.hpp>
#endif

namespace Ursa::Developer::Packaging
{
namespace
{
using Json = nlohmann::json;

PackageResult MakeResult(PackageStatus status, const String& message)
{
	return {status, ToStdString(message)};
}

String Lowered(String value)
{
	for (char& character : value)
	{
		if (character >= 'A' && character <= 'Z')
		{
			character = static_cast<char>(character - 'A' + 'a');
		}
	}
	return value;
}

bool IsSourceOnlyAsset(const VirtualPath& path)
{
	if (path.relative == "BuildManifest.json")
	{
		return true;
	}
	const auto dot = path.relative.rfind('.');
	if (dot == String::npos)
	{
		return false;
	}
	const String extension = Lowered(path.relative.substr(dot));
	return extension == ".meta" || extension == ".fbx" || extension == ".obj" || extension == ".mtl" ||
	       extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".ursashader" ||
	       extension == ".hlsl" || extension == ".hlsli" || extension == ".vert" || extension == ".frag" ||
	       extension == ".comp" || extension == ".glsl" || extension == ".cs" || extension == ".csproj";
}

bool HasScriptSources(const VirtualFileSystem& filesystem)
{
	auto files = filesystem.List(projectScheme);
	if (!files)
	{
		return false;
	}
	for (const auto& entry : files.value)
	{
		const String name = Lowered(entry.path.relative);
		if (name.size() >= 3 && name.substr(name.size() - 3) == ".cs")
		{
			return true;
		}
	}
	return false;
}

String ContentFingerprint(const Vector<UInt8>& bytes)
{
	UInt64 hash = 14695981039346656037ull;
	for (UInt8 value : bytes)
	{
		hash ^= value;
		hash *= 1099511628211ull;
	}
	std::ostringstream output;
	output << std::hex << std::setfill('0') << std::setw(16) << hash;
	return ToUrsaString(output.str());
}

#if defined(URSA_HAS_EDITOR_ASSET_PIPELINE)
Result<void> StageManagedPlayer(VirtualFileSystem& source, VirtualFileSystem& package, const String& configuration)
{
	if (!HasScriptSources(source))
	{
		return {};
	}
	auto service = Editor::ScriptBuildService::OpenProject(source);
	if (!service)
	{
		return Result<void>::Failure(service.error);
	}
	auto current = service.value->IsBuildCurrent(ScriptAssemblyGroup::Game, configuration);
	if (!current || !current.value)
	{
		return Result<void>::Failure(
		    current ? "Game scripts are stale or failed. Compile the current inputs before packaging." : current.error);
	}
	auto text = source.ReadText(VirtualPath::Parse("lib:ScriptBuild/Manifests/Game.json").value);
	if (!text)
	{
		return Result<void>::Failure(text.error);
	}
	Json manifest;
	try
	{
		manifest = Json::parse(ToStdString(text.value));
	}
	catch (const std::exception& error)
	{
		return Result<void>::Failure(ToUrsaString(error.what()));
	}
	if (manifest.value("Version", 0u) != 1 || manifest.value("Group", std::string{}) != "Game")
	{
		return Result<void>::Failure("Player package requires a versioned Game content manifest");
	}
	const auto stage = [&](const std::string& inputPath, const std::string& fingerprint,
	                       const String& outputPath) -> Result<void>
	{
		auto path = VirtualPath::Parse(ToUrsaString(inputPath));
		if (!path)
		{
			return Result<void>::Failure(path.error);
		}
		auto bytes = source.Read(path.value);
		if (!bytes)
		{
			return Result<void>::Failure(bytes.error);
		}
		if (ContentFingerprint(bytes.value) != ToUrsaString(fingerprint))
		{
			return Result<void>::Failure("Managed content fingerprint changed: " + path.value.ToString());
		}
		auto target = VirtualPath::Parse(outputPath);
		return target ? package.WriteAtomic(target.value, bytes.value) : Result<void>::Failure(target.error);
	};
	try
	{
		Set<String> names;
		for (auto& assembly : manifest.at("Assemblies"))
		{
			const String name = ToUrsaString(assembly.at("Name").get<std::string>());
			if (name.empty() || name.find('/') != String::npos || name.find('\\') != String::npos ||
			    name.find('.') == 0 || name.find("Editor") != String::npos || !names.insert(name).second)
			{
				return Result<void>::Failure("Game content includes an invalid, duplicate or Editor assembly");
			}
			const String output = String(projectScheme) + ":__UrsaManaged/" + name + ".dll";
			auto saved =
			    stage(assembly.at("Path").get<std::string>(), assembly.at("Fingerprint").get<std::string>(), output);
			if (!saved)
			{
				return saved;
			}
			assembly["Path"] = ToStdString(output);
			if (assembly.contains("PdbPath"))
			{
				const String symbols = String(projectScheme) + ":__UrsaManaged/" + name + ".pdb";
				saved = stage(assembly.at("PdbPath").get<std::string>(),
				              assembly.at("PdbFingerprint").get<std::string>(), symbols);
				if (!saved)
				{
					return saved;
				}
				assembly["PdbPath"] = ToStdString(symbols);
			}
		}
		const String catalog = String(projectScheme) + ":__UrsaManaged/ScriptTypeCatalog.json";
		auto saved = stage(manifest.at("TypeCatalog").get<std::string>(),
		                   manifest.at("CatalogFingerprint").get<std::string>(), catalog);
		if (!saved)
		{
			return saved;
		}
		manifest["TypeCatalog"] = ToStdString(catalog);
		const std::string serialized = manifest.dump(2);
		const auto* bytes = reinterpret_cast<const UInt8*>(serialized.data());
		saved = package.WriteAtomic(VirtualPath::Parse("prj:__UrsaManaged/Game.json").value,
		                            Vector<UInt8>(bytes, bytes + serialized.size()));
		if (!saved)
		{
			return saved;
		}
	}
	catch (const std::exception& error)
	{
		return Result<void>::Failure("Invalid managed Player content: " + ToUrsaString(error.what()));
	}
	return {};
}
#endif

bool HasImportedMetadata(const VirtualFileSystem& filesystem)
{
	auto files = filesystem.List(projectScheme);
	if (!files)
	{
		return false;
	}
	for (const VirtualFileEntry& entry : files.value)
	{
		if (entry.path.relative.size() < 5 || entry.path.relative.substr(entry.path.relative.size() - 5) != ".meta")
		{
			continue;
		}
		auto text = filesystem.ReadText(entry.path);
		if (!text)
		{
			continue;
		}
		try
		{
			const Json metadata = Json::parse(ToStdString(text.value));
			if (metadata.is_object() && metadata.contains("importer") && metadata["importer"].is_string() &&
			    !metadata["importer"].get<std::string>().empty())
			{
				return true;
			}
		}
		catch (const std::exception&)
		{
		}
	}
	return false;
}

Result<void> AddRootCatalogEntries(const VirtualFileSystem& filesystem, const String& scheme,
                                   Map<String, Json>& catalogEntries)
{
	auto files = filesystem.List(scheme);
	if (!files)
	{
		return Result<void>::Failure(files.error);
	}
	for (const VirtualFileEntry& entry : files.value)
	{
		if (entry.path.relative.size() < 5 || entry.path.relative.substr(entry.path.relative.size() - 5) != ".meta")
		{
			continue;
		}
		const String assetRelative = entry.path.relative.substr(0, entry.path.relative.size() - 5);
		auto assetPath = VirtualPath::Parse(scheme + ":" + assetRelative);
		if (!assetPath)
		{
			return Result<void>::Failure(assetPath.error);
		}
		if (!ResourceKindForPath(assetPath.value))
		{
			continue;
		}
		auto text = filesystem.ReadText(entry.path);
		if (!text)
		{
			return Result<void>::Failure(text.error);
		}
		try
		{
			const Json metadata = Json::parse(ToStdString(text.value));
			if (!metadata.is_object() || !metadata.contains("guid") || !metadata["guid"].is_string())
			{
				return Result<void>::Failure("Resource metadata has no GUID at " + entry.path.ToString());
			}
			auto guid = ResourceId::Parse(ToUrsaString(metadata["guid"].get<std::string>()));
			if (!guid)
			{
				return Result<void>::Failure(guid.error + " at " + entry.path.ToString());
			}
			const String key = guid.value.ToString() + ":0";
			catalogEntries[key] = {{"guid", ToStdString(guid.value.ToString())},
			                       {"localFileId", 0},
			                       {"isMainObject", true},
			                       {"kind", ToStdString(assetPath.value.FileName())},
			                       {"path", ToStdString(assetPath.value.ToString())}};
		}
		catch (const std::exception& exception)
		{
			return Result<void>::Failure("Cannot parse resource metadata at " + entry.path.ToString() + ": " +
			                             ToUrsaString(exception.what()));
		}
	}
	return {};
}

Result<Vector<UInt8>> JsonBytes(const Json& document)
{
	try
	{
		const std::string text = document.dump(2);
		Vector<UInt8> bytes;
		bytes.reserve(text.size());
		for (unsigned char value : text)
		{
			bytes.push_back(value);
		}
		return Result<Vector<UInt8>>::Success(std::move(bytes));
	}
	catch (const std::exception& error)
	{
		return Result<Vector<UInt8>>::Failure(ToUrsaString(error.what()));
	}
}
} // namespace

PackageResult BuildPackage(const PackageOptions& options)
{
	const String scriptConfiguration =
	    options.configuration ? ToUrsaString(*options.configuration) : String(URSA_BUILD_CONFIGURATION);
	Vector<std::filesystem::path> engineDirectories;
	Vector<std::filesystem::path> sourceEngineDirectories;
	Vector<std::filesystem::path> generatedEngineDirectories;
	for (const EngineInput& input : options.engineInputs)
	{
		engineDirectories.push_back(input.directory);
		(input.kind == EngineInputKind::Generated ? generatedEngineDirectories : sourceEngineDirectories)
		    .push_back(input.directory);
	}
	VirtualFileSystem source;
#if defined(URSA_HAS_EDITOR_ASSET_PIPELINE)
	if (!options.projectRoot.empty())
	{
		if (options.output.empty())
		{
			return MakeResult(PackageStatus::InvalidArguments, "Package output is required");
		}
		auto project = Editor::AssetImportPipeline::OpenProject(
		    options.projectRoot,
		    sourceEngineDirectories.empty() ? std::filesystem::path{} : sourceEngineDirectories.front());
		if (!project)
		{
			return MakeResult(PackageStatus::Failed, project.error);
		}
		Editor::AssetImportOptions importOptions;
		importOptions.profile = "Player";
		importOptions.configuration = scriptConfiguration;
		importOptions.target = ToUrsaString(options.contentTarget);
		auto prepared = Editor::AssetImportPipeline::Prepare(*project.value, importOptions);
		if (!prepared)
		{
			return MakeResult(PackageStatus::Failed, prepared.error);
		}
		auto packagePath = std::filesystem::absolute(options.output);
		std::error_code outputDirectoryError;
		std::filesystem::create_directories(packagePath.parent_path(), outputDirectoryError);
		if (outputDirectoryError)
		{
			return MakeResult(PackageStatus::Failed, ToUrsaString("Cannot create package output directory: " +
			                                                      outputDirectoryError.message()));
		}
		VirtualFileSystem destination;
		auto mounted = destination.Mount("out", packagePath.parent_path(), MountAccess::ReadWrite);
		auto path = VirtualPath::Parse("out:" + PathToUrsaString(packagePath.filename()));
		auto built = mounted && path ? PakBuilder::Build(prepared.value.runtimeFiles, {engineScheme, projectScheme},
		                                                 destination, path.value)
		                             : Result<void>::Failure(mounted ? path.error : mounted.error);
		if (!built)
		{
			return MakeResult(PackageStatus::Failed, built.error);
		}
		return MakeResult(PackageStatus::Succeeded,
		                  ToUrsaString("Built current project content: " + packagePath.string()));
	}
#endif
	if (options.output.empty() || engineDirectories.empty())
	{
		return MakeResult(PackageStatus::InvalidArguments, "Package Engine sources and output are required");
	}
	for (const auto& directory : engineDirectories)
	{
		auto mounted = source.Mount(engineScheme, directory, MountAccess::ReadOnly);
		if (!mounted)
		{
			return MakeResult(PackageStatus::Failed, mounted.error);
		}
	}
	if (!options.projectDirectory.empty())
	{
		auto projectMounted = source.Mount(projectScheme, options.projectDirectory, MountAccess::ReadOnly);
		if (!projectMounted)
		{
			return MakeResult(PackageStatus::Failed, projectMounted.error);
		}
		auto projectFiles = source.List(projectScheme);
		if (!projectFiles)
		{
			return MakeResult(PackageStatus::Failed, projectFiles.error);
		}
		for (const VirtualFileEntry& entry : projectFiles.value)
		{
			if (entry.path.relative.compare(0, String("__UrsaCooked/").size(), "__UrsaCooked/") == 0 ||
			    entry.path.relative.compare(0, String("__UrsaManaged/").size(), "__UrsaManaged/") == 0)
			{
				return MakeResult(PackageStatus::Failed,
				                  ToUrsaString("Project Assets uses the reserved package staging directory: " +
				                               ToStdString(entry.path.ToString())));
			}
		}
	}
	VirtualFileSystem engineInputs;
	for (const auto& directory : sourceEngineDirectories)
	{
		auto mounted = engineInputs.Mount("source", directory, MountAccess::ReadOnly);
		if (!mounted)
		{
			return MakeResult(PackageStatus::Failed, mounted.error);
		}
	}
	for (const auto& directory : generatedEngineDirectories)
	{
		VirtualFileSystem generated;
		auto mounted = generated.Mount("built", directory, MountAccess::ReadOnly);
		if (!mounted)
		{
			return MakeResult(PackageStatus::Failed, mounted.error);
		}
		auto valid = ValidateBuildResources(generated, "built", scriptConfiguration, HasScriptSources(source),
		                                    sourceEngineDirectories.empty() ? nullptr : &engineInputs);
		if (!valid)
		{
			return MakeResult(PackageStatus::Failed, valid.error);
		}
	}
	if (generatedEngineDirectories.empty())
	{
		auto files = engineInputs.List("source");
		if (files && std::any_of(files.value.begin(), files.value.end(), [](const auto& entry)
		                         { return PathFromUrsaString(entry.path.relative).extension() == ".ursashader"; }))
		{
			return MakeResult(
			    PackageStatus::Failed,
			    "Source packaging requires the project import pipeline; use UrsaPak --project-root <project> "
			    "--configuration <configuration> --output <Content.pak>");
		}
	}
	VirtualFileSystem packageSource;
	auto engineCatalogStage =
	    packageSource.MountProvider(engineScheme, std::make_shared<MemoryFileProvider>(), MountAccess::ReadWrite);
	if (!engineCatalogStage)
	{
		return MakeResult(PackageStatus::Failed, engineCatalogStage.error);
	}
	for (const auto& directory : engineDirectories)
	{
		auto mounted = packageSource.Mount(engineScheme, directory, MountAccess::ReadOnly);
		if (!mounted)
		{
			return MakeResult(PackageStatus::Failed, mounted.error);
		}
	}
	if (!options.projectDirectory.empty())
	{
		auto stagedMount =
		    packageSource.MountProvider(projectScheme, std::make_shared<MemoryFileProvider>(), MountAccess::ReadWrite);
		if (!stagedMount)
		{
			return MakeResult(PackageStatus::Failed, stagedMount.error);
		}
		auto mounted = packageSource.Mount(projectScheme, options.projectDirectory, MountAccess::ReadOnly);
		if (!mounted)
		{
			return MakeResult(PackageStatus::Failed, mounted.error);
		}
	}
#if defined(URSA_HAS_EDITOR_ASSET_PIPELINE)
	auto stagedEngine = std::make_shared<MemoryFileProvider>();
	VirtualFileSystem stagedFiles;
	auto mountedEngine = stagedFiles.MountProvider(engineScheme, stagedEngine, MountAccess::ReadWrite);
	if (!mountedEngine)
	{
		return MakeResult(PackageStatus::Failed, mountedEngine.error);
	}
	for (const auto& provider : packageSource.Providers())
	{
		auto mounted = stagedFiles.MountProvider(provider.scheme, provider.provider, provider.access);
		if (!mounted)
		{
			return MakeResult(PackageStatus::Failed, mounted.error);
		}
	}
	packageSource = std::move(stagedFiles);
#endif
	Map<String, Json> catalogEntries;
	auto engineMetadata = AddRootCatalogEntries(packageSource, engineScheme, catalogEntries);
	if (!engineMetadata)
	{
		return MakeResult(PackageStatus::Failed, engineMetadata.error);
	}
	if (!options.projectDirectory.empty())
	{
		auto projectMetadata = AddRootCatalogEntries(packageSource, projectScheme, catalogEntries);
		if (!projectMetadata)
		{
			return MakeResult(PackageStatus::Failed, projectMetadata.error);
		}
	}
	std::error_code error;
	const bool hasLibrary = !options.projectDirectory.empty() && !options.libraryDirectory.empty() &&
	                        std::filesystem::is_directory(options.libraryDirectory, error) && !error;
	if (hasLibrary)
	{
		auto libraryMounted = source.Mount(editorLibraryScheme, options.libraryDirectory, MountAccess::ReadOnly);
		if (!libraryMounted)
		{
			return MakeResult(PackageStatus::Failed, libraryMounted.error);
		}
	}
#if defined(URSA_HAS_EDITOR_ASSET_PIPELINE)
	else if (!options.projectDirectory.empty() && HasImportedMetadata(source))
	{
		return MakeResult(PackageStatus::Failed,
		                  "Imported assets require their current Library cache; pass --library <Library>");
	}
#else
	else if (!options.projectDirectory.empty() && HasImportedMetadata(source))
	{
		return MakeResult(PackageStatus::Failed,
		                  "Imported assets cannot be packaged without Editor asset import support");
	}
#endif
#if defined(URSA_HAS_EDITOR_ASSET_PIPELINE)
	auto managed = StageManagedPlayer(source, packageSource, scriptConfiguration);
	if (!managed)
	{
		return MakeResult(PackageStatus::Failed, managed.error);
	}
#endif
	UInt32 catalogEntryCount = 0;
	UInt32 projectAssetCount = 0;
#if defined(URSA_HAS_EDITOR_ASSET_PIPELINE)
	if (hasLibrary)
	{
		auto database = Editor::AssetDatabase::Open(source, projectScheme);
		if (!database)
		{
			return MakeResult(PackageStatus::Failed, database.error);
		}
		auto refreshedDatabase = database.value->Refresh();
		if (!refreshedDatabase)
		{
			return MakeResult(PackageStatus::Failed, refreshedDatabase.error);
		}
		projectAssetCount = static_cast<UInt32>(database.value->Assets().size());
		auto artifacts = database.value->CurrentImportedArtifacts();
		if (!artifacts)
		{
			return MakeResult(PackageStatus::Failed, artifacts.error);
		}
		if (!artifacts.value.empty())
		{
			for (const Editor::ImportedArtifactRecord& artifact : artifacts.value)
			{
				auto bytes = source.Read(artifact.path);
				if (!bytes)
				{
					return MakeResult(PackageStatus::Failed, bytes.error);
				}
				std::filesystem::path extension =
				    std::filesystem::u8path(ToStdString(artifact.path.relative)).extension();
				if (extension.empty())
				{
					extension = ".bin";
				}
				const String relative = String("__UrsaCooked/") + artifact.guid.ToString() + "/" +
				                        ToUrsaString(std::to_string(artifact.localFileId)) +
				                        ToUrsaString(extension.generic_string());
				auto cookedPath = VirtualPath::Parse(String(projectScheme) + ":" + relative);
				if (!cookedPath)
				{
					return MakeResult(PackageStatus::Failed, cookedPath.error);
				}
				auto staged = packageSource.WriteAtomic(cookedPath.value, bytes.value);
				if (!staged)
				{
					return MakeResult(PackageStatus::Failed, staged.error);
				}
				const String catalogKey =
				    artifact.guid.ToString() + ":" + ToUrsaString(std::to_string(artifact.localFileId));
				if (artifact.isMainObject && artifact.localFileId != 0)
				{
					catalogEntries.erase(artifact.guid.ToString() + ":0");
				}
				catalogEntries[catalogKey] = {{"guid", ToStdString(artifact.guid.ToString())},
				                              {"localFileId", artifact.localFileId},
				                              {"isMainObject", artifact.isMainObject},
				                              {"kind", ToStdString(artifact.kind)},
				                              {"path", ToStdString(cookedPath.value.ToString())}};
			}
		}
	}
#endif
	Json catalog = {{"format", "UrsaAssetCatalog"}, {"version", 2}, {"assets", Json::array()}};
	for (const auto& entry : catalogEntries)
	{
		catalog["assets"].push_back(entry.second);
	}
	catalogEntryCount = static_cast<UInt32>(catalogEntries.size());
	const String catalogScheme = options.projectDirectory.empty() ? engineScheme : projectScheme;
	auto catalogPath = VirtualPath::Parse(catalogScheme + ":__UrsaCooked/AssetCatalog.ursacatalog");
	auto catalogBytes = JsonBytes(catalog);
	if (!catalogPath || !catalogBytes)
	{
		return MakeResult(PackageStatus::Failed, !catalogPath ? catalogPath.error : catalogBytes.error);
	}
	auto stagedCatalog = packageSource.WriteAtomic(catalogPath.value, catalogBytes.value);
	if (!stagedCatalog)
	{
		return MakeResult(PackageStatus::Failed, stagedCatalog.error);
	}
	Vector<PakEntryData> entries;
	for (const String& scheme : packageSource.Schemes())
	{
		if (scheme != engineScheme && scheme != projectScheme)
		{
			continue;
		}
		auto files = packageSource.List(scheme);
		if (!files)
		{
			return MakeResult(PackageStatus::Failed, files.error);
		}
		for (const VirtualFileEntry& file : files.value)
		{
			if (IsSourceOnlyAsset(file.path))
			{
				continue;
			}
			auto bytes = packageSource.Read(file.path);
			if (!bytes)
			{
				return MakeResult(PackageStatus::Failed, bytes.error);
			}
			entries.push_back({file.path, std::move(bytes.value)});
		}
	}
	if (!options.looseOutput.empty())
	{
		auto looseOutput = std::filesystem::absolute(options.looseOutput, error);
		if (error)
		{
			return MakeResult(PackageStatus::Failed, "Cannot resolve loose content output path");
		}
		VirtualFileSystem loose;
		for (const auto& mapping :
		     Vector<std::pair<String, String>>{{engineScheme, "Engine"}, {projectScheme, "Project"}})
		{
			auto provider = DirectoryFileProvider::Open(looseOutput / PathFromUrsaString(mapping.second), true);
			if (!provider)
			{
				return MakeResult(PackageStatus::Failed, provider.error);
			}
			auto mounted = loose.MountProvider(mapping.first, provider.value, MountAccess::ReadWrite);
			if (!mounted)
			{
				return MakeResult(PackageStatus::Failed, mounted.error);
			}
		}
		for (const auto& entry : entries)
		{
			auto written = loose.WriteAtomic(entry.path, entry.bytes);
			if (!written)
			{
				return MakeResult(PackageStatus::Failed, written.error);
			}
		}
	}
	auto encoded = PakBuilder::Encode(std::move(entries));
	if (!encoded)
	{
		return MakeResult(PackageStatus::Failed, encoded.error);
	}
	const auto output = std::filesystem::absolute(options.output, error);
	if (error)
	{
		return MakeResult(PackageStatus::Failed, "Cannot resolve package output path");
	}
	std::filesystem::create_directories(output.parent_path(), error);
	if (error)
	{
		return MakeResult(PackageStatus::Failed,
		                  ToUrsaString("Cannot create package output directory: " + error.message()));
	}
	auto provider = DirectoryFileProvider::Open(output.parent_path(), true);
	if (!provider)
	{
		return MakeResult(PackageStatus::Failed,
		                  ToUrsaString("Cannot open package output directory: " + ToStdString(provider.error)));
	}
	VirtualFileSystem destination;
	auto mounted = destination.MountProvider("out", provider.value, MountAccess::ReadWrite);
	auto packagePath = VirtualPath::Parse("out:" + PathToUrsaString(output.filename()));
	if (!mounted || !packagePath)
	{
		return MakeResult(PackageStatus::Failed, !mounted ? mounted.error : packagePath.error);
	}
	auto written = destination.WriteAtomic(packagePath.value, encoded.value);
	if (!written)
	{
		return MakeResult(PackageStatus::Failed, written.error);
	}
	auto package = PakArchive::Open(output);
	if (!package)
	{
		return MakeResult(PackageStatus::Failed, package.error);
	}
	std::ostringstream summary;
	summary << "Built " << output.string() << " with " << package.value->Schemes().size() << " resource schemes, "
	        << projectAssetCount << " project assets, and " << catalogEntryCount << " imported asset entries";
	return MakeResult(PackageStatus::Succeeded, ToUrsaString(summary.str()));
}
} // namespace Ursa::Developer::Packaging
