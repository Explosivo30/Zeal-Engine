#include "Project.h"

#include <fstream>
#include <json.hpp>
#include <stdexcept>

Project Project::Open(const std::filesystem::path& projectFile)
{
    const std::filesystem::path filePath =
        std::filesystem::absolute(projectFile).lexically_normal();

    std::ifstream input(filePath);
    if (!input.is_open()) {
        throw std::runtime_error("Could not open project: " + filePath.string());
    }

    const nlohmann::json document = nlohmann::json::parse(input);

    const nlohmann::json& version = document.at("formatVersion");
    if (!version.is_number_integer() || version != 1) {
        throw std::runtime_error("Unsupported project format: " + filePath.string());
    }

    Project project;
    project.name = document.at("name").get<std::string>();
    project.root = filePath.parent_path();
    return project;
}

const std::string& Project::Name() const 
{
    return name;
}

const std::filesystem::path& Project::Root() const
{
    return root;
}