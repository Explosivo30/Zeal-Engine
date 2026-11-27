#pragma once

#include <filesystem>
#include <string>

class Project
{
public:
	static Project Open(const std::filesystem::path& projectFile);
    static Project Create(const std::filesystem::path& projectFolder);

	const std::string& Name() const;

	const std::filesystem::path& Root() const;

private:
	std::string name;
	std::filesystem::path root;
};

