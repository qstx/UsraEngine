#include <IdeBridge/Navigation.hpp>
#include <iostream>
#include <string>

int wmain(int argumentCount, wchar_t** arguments)
{
	if (argumentCount != 6)
	{
		std::cerr << "Usage: UrsaIdeBridge <devenv.exe> <solution.sln> <source.cs> <line> <column>\n";
		return 2;
	}
	try
	{
		return Ursa::Developer::OpenSource(arguments[1], arguments[2], arguments[3], std::stoi(arguments[4]),
		                                   std::stoi(arguments[5]));
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
