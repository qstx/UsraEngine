#include <Commands/ShaderImportService.hpp>
#include <Core/StringInterop.hpp>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{
Ursa::Developer::ShaderImportOptions ParseArguments(int argc, char** argv)
{
	Ursa::Developer::ShaderImportOptions result;
	for (int index = 1; index < argc; ++index)
	{
		const std::string_view name(argv[index]);
		if (index + 1 >= argc)
		{
			throw std::runtime_error("Missing value for argument " + std::string(name));
		}
		if (name == "--configuration")
		{
			result.configuration = argv[++index];
			continue;
		}
		const std::filesystem::path value = std::filesystem::u8path(argv[++index]);
		if (name == "--source-root")
		{
			result.sourceRoot = value;
		}
		else if (name == "--output-root")
		{
			result.outputRoot = value;
		}
		else if (name == "--cache-root")
		{
			result.cacheRoot = value;
		}
		else if (name == "--dxc")
		{
			result.dxc = value;
		}
		else if (name == "--spirv-val")
		{
			result.spirvValidator = value;
		}
		else if (name == "--spirv-cross")
		{
			result.spirvCross = value;
		}
		else if (name == "--managed-root")
		{
			result.managedRoot = value;
		}
		else
		{
			throw std::runtime_error("Unknown argument " + std::string(name));
		}
	}
	if (result.sourceRoot.empty() || result.outputRoot.empty() || result.cacheRoot.empty() || result.dxc.empty() ||
	    result.spirvValidator.empty() || result.spirvCross.empty() || result.configuration.empty())
	{
		throw std::runtime_error(
		    "Usage: UrsaShaderImporter --source-root PATH --output-root PATH --cache-root PATH --dxc PATH "
		    "--spirv-val PATH --spirv-cross PATH --configuration CONFIG [--managed-root PATH]");
	}
	return result;
}
} // namespace

int main(int argc, char** argv)
{
	using namespace Ursa;
	using namespace Ursa::Developer;
	try
	{
		const ShaderImportOptions options = ParseArguments(argc, argv);
		auto imported = ShaderImportService::Run(options);
		if (!imported)
		{
			std::cerr << ToStdString(imported.error) << '\n';
			return 1;
		}
		if (imported.value.outcome == ShaderImportOutcome::Current)
		{
			std::cout << "Engine resources are current for " << options.configuration.c_str() << '\n';
		}
		else
		{
			std::cout << "Prepared " << imported.value.shaderAssetCount << " Shader assets and engine resources for "
			          << options.configuration.c_str() << '\n';
		}
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
