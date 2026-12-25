#include <Packaging/Packaging.hpp>

#include <filesystem>
#include <iostream>
#include <string>

namespace
{
constexpr const char* usage = "Usage: UrsaPak --engine <assets> [--engine-generated <assets>] [--project <assets>] "
                              "[--library <Library>] --output <Content.pak>\n";
}

int main(int argc, char** argv)
{
	using namespace Ursa::Developer::Packaging;
	PackageOptions options;
	for (int index = 1; index < argc; ++index)
	{
		const std::string option = argv[index];
		if (index + 1 >= argc)
		{
			std::cerr << usage;
			return 2;
		}
		if (option == "--target")
		{
			options.contentTarget = argv[++index];
			continue;
		}
		if (option == "--configuration")
		{
			options.configuration = std::string(argv[++index]);
			continue;
		}
		const auto path = std::filesystem::u8path(argv[++index]);
		if (option == "--loose-output")
		{
			options.looseOutput = path;
		}
		else if (option == "--output")
		{
			options.output = path;
		}
		else if (option == "--project-root")
		{
			options.projectRoot = path;
		}
		else if (option == "--project")
		{
			options.projectDirectory = path;
		}
		else if (option == "--library")
		{
			options.libraryDirectory = path;
		}
		else if (option == "--engine" || option == "--engine-generated")
		{
			options.engineInputs.push_back(
			    {path, option == "--engine-generated" ? EngineInputKind::Generated : EngineInputKind::Source});
		}
		else
		{
			std::cerr << "Unknown package option: " << option << '\n';
			return 2;
		}
	}
	const PackageResult result = BuildPackage(options);
	if (result.status == PackageStatus::Succeeded)
	{
		std::cout << result.message << '\n';
		return 0;
	}
	std::cerr << result.message << '\n';
	return result.status == PackageStatus::InvalidArguments ? 2 : 1;
}
