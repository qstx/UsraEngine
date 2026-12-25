#include <Assets/SceneAuthor.hpp>
#include <iostream>
#include <stdexcept>

int main(int count, char** values)
{
	try
	{
		if (count != 3)
		{
			throw std::runtime_error("Usage: UrsaSceneAuthor <Assets directory> <manifest.json>");
		}
		return Ursa::Editor::RunSceneAuthor(std::filesystem::u8path(values[1]), std::filesystem::u8path(values[2]));
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
