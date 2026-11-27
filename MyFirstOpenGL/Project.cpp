#include "Project.h"
#include "Scene.h"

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

Project Project::Create(const std::filesystem::path& projectFolder)
{
    namespace fs = std::filesystem;
    const fs::path root = fs::absolute(projectFolder).lexically_normal();
    const fs::path folderName = root.filename();
    if (folderName.empty() || folderName.native().back() == L'.' || folderName.native().back() == L' ') {
        throw std::runtime_error("Choose a valid project name.");
    }

    const fs::path assets = root / "Assets";
    const fs::path scenes = assets / "Scenes";
    const fs::path scripts = root / "Scripts";
    const fs::path sceneFile = scenes / "Principal.zealscene";
    const fs::path projectFile = root / (folderName.wstring() + L".zeal");

    // Create the project in a new folder so existing files cannot be overwritten.
    if (!fs::create_directory(root)) {
        throw std::runtime_error("A folder with that project name already exists. Choose another name or location.");
    }

    try {
        fs::create_directories(scenes);
        fs::create_directory(scripts);
        Scene initialScene;
        initialScene.Save(sceneFile);

        const nlohmann::json descriptor = {{"formatVersion", 1}, {"name", folderName.u8string()}};
        std::ofstream output(projectFile);
        output.exceptions(std::ios::failbit | std::ios::badbit);
        output << descriptor.dump(4) << '\n';
        output.close();
        return Project::Open(projectFile);
    } catch (...) {
        std::error_code ignored;
        const fs::path partialScene = scenes / "Principal.zealscene.tmp";
        for (const fs::path& path : {projectFile, partialScene, sceneFile, scripts, scenes, assets, root}) {
            fs::remove(path, ignored);
        }
        throw;
    }
}

const std::string& Project::Name() const 
{
    return name;
}

const std::filesystem::path& Project::Root() const
{
    return root;
}