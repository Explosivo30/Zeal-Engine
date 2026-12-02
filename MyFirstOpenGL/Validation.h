#pragma once
#include "Editor.h"
#include <filesystem>
void RunCoreTests(const std::filesystem::path& folder);
void RunOpenGL46Tests(const Renderer& renderer);
void RunScriptReloadTests(const std::filesystem::path& project,const std::filesystem::path& folder);
void RunLivePlayTest(Editor& editor, bool verifyStarter = false);
void RunProjectChangeTests(Editor& editor, const std::filesystem::path& folder);
void RunShopTests(const std::filesystem::path& root,const std::filesystem::path& output);
void RunEditorTests(Editor& editor,Renderer& renderer,AssetManager& assets,const std::filesystem::path& folder);
void RunAA4Tests(Editor& editor,Renderer& renderer,AssetManager& assets,const std::filesystem::path& folder);
// Uses the production event loop and async loader, including cancellation and Play.
class LoadingValidation {
public:
    LoadingValidation(Editor& editor,Renderer& renderer,AssetManager& assets,GLFWwindow* window,
                      const std::filesystem::path& output);
    bool AfterFrame(int width,int height);
private:
    Editor& editor;Renderer& renderer;AssetManager& assets;GLFWwindow* window;
    std::filesystem::path output;
    double start=0,last=0,maxGap=0;
    int stage=0,frames=0,loadingFrames=0;
};
class InputValidation {
public:
    explicit InputValidation(Editor& editor);
    void BeforeFrame(int frame);
    void AfterFrame(int frame);
private:
    Editor& editor;
    Scene original;
    EditorCamera camera;
    uint32_t selection;
    size_t count;
    ImVec2 destination{};
    bool aa4=false;
};

class FPSInputValidation {
public:
    FPSInputValidation(Editor& editor,const std::filesystem::path& root,GLFWwindow* window);
    void BeforeFrame(int frame);
    void AfterFrame(int frame);
private:
    Editor& editor;
    Scene original,sector;
    EditorCamera editCamera;
    uint32_t selection=0;
    GLFWwindow* window;
    glm::vec3 start{0},released{0};
    ImVec2 target{};
};
class BuyInputValidation {
public:
    BuyInputValidation(Editor& editor,const std::filesystem::path& root,GLFWwindow* window);
    void BeforeFrame(int frame);
    void AfterFrame(int frame);
private:
    Editor& editor;
    Scene original,sector;
    EditorCamera camera;
    uint32_t selection;
    GLFWwindow* window;
    glm::vec3 released{0};
};
