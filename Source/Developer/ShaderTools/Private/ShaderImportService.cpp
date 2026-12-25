#include <Commands/ShaderImportService.hpp>
#include <Core/StringInterop.hpp>
#include <Shader/ShaderImporter.hpp>
#include <Vfs/AssetRoots.hpp>
#include <Vfs/BuildResourceManifest.hpp>
#include <Vfs/MemoryFileProvider.hpp>
#include <Vfs/VirtualFileSystem.hpp>
#include <algorithm>
#include <exception>
#include <memory>
#include <stdexcept>
#include <utility>

namespace Ursa::Developer
{
namespace
{
void CreateDirectory(const std::filesystem::path& path)
{
	std::error_code error;
	std::filesystem::create_directories(path, error);
	if (error)
	{
		throw std::runtime_error("Cannot create directory " + path.u8string() + ": " + error.message());
	}
}
} // namespace

Result<ShaderImportReport> ShaderImportService::Run(const ShaderImportOptions& options)
{
	VirtualFileSystem published;
	try
	{
		CreateDirectory(options.outputRoot);
		CreateDirectory(options.cacheRoot);
		auto publishedMount = published.Mount("built", options.outputRoot, MountAccess::ReadWrite);
		if (!publishedMount)
		{
			throw std::runtime_error(ToStdString(publishedMount.error));
		}
		VirtualFileSystem filesystem;
		auto sourceMount = filesystem.Mount("ursa", options.sourceRoot, MountAccess::ReadOnly);
		if (!sourceMount)
		{
			throw std::runtime_error(ToStdString(sourceMount.error));
		}
		auto outputMount =
		    filesystem.MountProvider("generated", std::make_shared<MemoryFileProvider>(), MountAccess::ReadWrite);
		if (!outputMount)
		{
			throw std::runtime_error(ToStdString(outputMount.error));
		}
		auto cacheMount = filesystem.Mount("shadercache", options.cacheRoot, MountAccess::ReadWrite);
		if (!cacheMount)
		{
			throw std::runtime_error(ToStdString(cacheMount.error));
		}
		Shader::DxcShaderCompiler compiler({options.dxc, options.spirvValidator, options.spirvCross});
		auto version = compiler.Version();
		if (!version)
		{
			throw std::runtime_error(ToStdString(version.error));
		}
		auto inputs = SnapshotBuildResourceFiles(filesystem, "ursa");
		if (!inputs)
		{
			throw std::runtime_error(ToStdString(inputs.error));
		}
		const auto executable = CurrentExecutablePath();
		auto producerMount = filesystem.Mount("producer", executable.parent_path(), MountAccess::ReadOnly);
		if (!producerMount)
		{
			throw std::runtime_error(ToStdString(producerMount.error));
		}
		auto producerBytes =
		    filesystem.Read(VirtualPath::Parse("producer:" + PathToUrsaString(executable.filename())).value);
		if (!producerBytes)
		{
			throw std::runtime_error(ToStdString(producerBytes.error));
		}
		const String preparationVersion =
		    version.value + "\nUrsaResourceProducer " + BuildResourceFingerprint(producerBytes.value);
		Vector<BuildResourceFile> managedRecords;
		if (!options.managedRoot.empty())
		{
			auto managedMount = filesystem.Mount("managed", options.managedRoot, MountAccess::ReadOnly);
			if (!managedMount)
			{
				throw std::runtime_error(ToStdString(managedMount.error));
			}
			auto managedRoots = filesystem.Roots("managed");
			if (!managedRoots || managedRoots.value.empty() ||
			    PathToUrsaString(managedRoots.value.front().filename()) != options.configuration)
			{
				throw std::runtime_error("Managed input directory must identify the requested build configuration");
			}
			for (const String name : {"Ursa.ManagedHost.dll", "Ursa.ManagedHost.deps.json",
			                          "Ursa.ManagedHost.runtimeconfig.json", "Ursa.Runtime.dll"})
			{
				auto bytes = filesystem.Read(VirtualPath::Parse("managed:" + name).value);
				if (!bytes)
				{
					throw std::runtime_error(ToStdString(bytes.error));
				}
				managedRecords.push_back({"Managed/" + name, BuildResourceFingerprint(bytes.value),
				                          static_cast<UInt64>(bytes.value.size())});
				auto saved = filesystem.WriteAtomic(VirtualPath::Parse("generated:Managed/" + name).value, bytes.value);
				if (!saved)
				{
					throw std::runtime_error(ToStdString(saved.error));
				}
			}
		}
		auto current = ValidateBuildResources(published, "built", options.configuration, !options.managedRoot.empty(),
		                                      &filesystem, "ursa");
		bool managedMatches = true;
		if (current)
		{
			for (const auto& record : managedRecords)
			{
				managedMatches &= std::any_of(current.value.outputs.begin(), current.value.outputs.end(),
				                              [&](const auto& output)
				                              {
					                              return output.path == record.path &&
					                                     output.fingerprint == record.fingerprint &&
					                                     output.size == record.size;
				                              });
			}
		}
		if (current && current.value.compilerVersion == preparationVersion &&
		    current.value.managed == !options.managedRoot.empty() && managedMatches)
		{
			return Result<ShaderImportReport>::Success({ShaderImportOutcome::Current, 0});
		}
		auto oldManifest = published.Exists(VirtualPath::Parse("built:BuildManifest.json").value);
		if (oldManifest && oldManifest.value)
		{
			auto removed = published.Remove(VirtualPath::Parse("built:BuildManifest.json").value);
			if (!removed)
			{
				throw std::runtime_error(ToStdString(removed.error));
			}
		}
		auto imported = Shader::ShaderImporter::ImportAll(filesystem, compiler, version.value, "ursa", "generated",
		                                                  VirtualPath::Parse("shadercache:Shader").value);
		if (!imported)
		{
			throw std::runtime_error(ToStdString(imported.error));
		}
		for (const Shader::ShaderAsset& shader : imported.value)
		{
			auto sourcePath = VirtualPath::Parse(shader.sourcePath);
			if (!sourcePath)
			{
				throw std::runtime_error(ToStdString(sourcePath.error));
			}
			auto sourceMetadataPath = VirtualPath::Parse(shader.sourcePath + ".meta");
			if (!sourceMetadataPath)
			{
				throw std::runtime_error(ToStdString(sourceMetadataPath.error));
			}
			auto metadata = filesystem.Read(sourceMetadataPath.value);
			if (!metadata)
			{
				throw std::runtime_error("Generated Shader assets require source .meta GUIDs: " +
				                         ToStdString(sourcePath.value.ToString()));
			}
			std::filesystem::path relative = PathFromUrsaString(sourcePath.value.relative);
			relative.replace_extension(".ursashaderasset");
			auto artifactPath = VirtualPath::Parse("generated:" + PathToUrsaString(relative));
			if (!artifactPath)
			{
				throw std::runtime_error(ToStdString(artifactPath.error));
			}
			auto outputMetadataPath = VirtualPath::Parse(artifactPath.value.ToString() + ".meta");
			if (!outputMetadataPath)
			{
				throw std::runtime_error(ToStdString(outputMetadataPath.error));
			}
			auto copiedMetadata = filesystem.WriteAtomic(outputMetadataPath.value, metadata.value);
			if (!copiedMetadata)
			{
				throw std::runtime_error(ToStdString(copiedMetadata.error));
			}
		}
		auto outputs = SnapshotBuildResourceFiles(filesystem, "generated");
		auto finalInputs = SnapshotBuildResourceFiles(filesystem, "ursa");
		if (!outputs || !finalInputs || !EqualBuildResourceFiles(inputs.value, finalInputs.value))
		{
			throw std::runtime_error("Engine resource inputs changed during preparation or outputs could not be read");
		}
		for (const auto& output : outputs.value)
		{
			auto bytes = filesystem.Read(VirtualPath::Parse("generated:" + output.path).value);
			auto saved = bytes ? published.WriteAtomic(VirtualPath::Parse("built:" + output.path).value, bytes.value)
			                   : Result<void>::Failure(bytes.error);
			if (!saved)
			{
				throw std::runtime_error(ToStdString(saved.error));
			}
		}
		auto previousFiles = published.List("built");
		if (!previousFiles)
		{
			throw std::runtime_error(ToStdString(previousFiles.error));
		}
		for (const auto& previous : previousFiles.value)
		{
			const auto extension = PathFromUrsaString(previous.path.relative).extension();
			const bool generatedShader = previous.path.relative.find("Shaders/") == 0 &&
			                             (extension == ".ursashaderasset" || extension == ".meta");
			const bool generatedManaged = previous.path.relative.find("Managed/") == 0;
			if ((generatedShader || generatedManaged) &&
			    std::none_of(outputs.value.begin(), outputs.value.end(),
			                 [&](const auto& output) { return output.path == previous.path.relative; }))
			{
				auto removed = published.Remove(previous.path);
				if (!removed)
				{
					throw std::runtime_error(ToStdString(removed.error));
				}
			}
		}
		BuildResourceManifest manifest;
		manifest.configuration = options.configuration;
		manifest.compilerVersion = preparationVersion;
		manifest.managed = !options.managedRoot.empty();
		manifest.inputs = std::move(inputs.value);
		manifest.outputs = std::move(outputs.value);
		auto savedManifest = WriteBuildResourceManifest(published, "built", manifest);
		if (!savedManifest)
		{
			throw std::runtime_error(ToStdString(savedManifest.error));
		}
		return Result<ShaderImportReport>::Success({ShaderImportOutcome::Prepared, imported.value.size()});
	}
	catch (const std::exception& error)
	{
		if (published.IsMounted("built"))
		{
			auto exists = published.Exists(VirtualPath::Parse("built:BuildManifest.json").value);
			if (exists && exists.value)
			{
				published.Remove(VirtualPath::Parse("built:BuildManifest.json").value);
			}
		}
		return Result<ShaderImportReport>::Failure(ToUrsaString(error.what()));
	}
}
} // namespace Ursa::Developer
