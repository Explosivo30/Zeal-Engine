#include "PlayerApp.h"
#include "../EngineRuntimeZeal/Platform.h"

#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

#if defined(_WIN32)
// Prefer discrete GPU over integrated graphics on dual-GPU Windows laptops (Optimus / Switchable Graphics)
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

int main(int argc, char** argv) {
    PlayerLaunchOptions options;
    bool attachConsole = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--game" && i + 1 < argc) {
            options.gameRoot = std::filesystem::u8path(argv[++i]);
        } else if (arg == "--scene" && i + 1 < argc) {
            options.overrideScene = std::filesystem::u8path(argv[++i]);
        } else if (arg == "--screenshot" && i + 1 < argc) {
            options.screenshotPath = std::filesystem::u8path(argv[++i]);
        } else if (arg == "--smoke-test") {
            options.smokeTest = true;
        } else if (arg == "--strict-scripts") {
            options.strictScripts = true;
        } else if (arg == "--smoke-click" && i + 1 < argc) {
            options.smokeClickTargets.push_back(argv[++i]);
        } else if (arg == "--console") {
            attachConsole = true;
        } else if (arg == "--smoke-frames" && i + 1 < argc) {
            options.smokeFrames = std::atoi(argv[++i]);
        }
    }

    if (options.smokeTest || attachConsole) {
        Zeal::Platform::AttachParentConsoleIfAvailable();
    }

    try {
        PlayerApp app(std::move(options));
        return app.Run();
    } catch (const std::exception& error) {
        std::cerr << "[ZealPlayer] Fatal error: " << error.what() << '\n';
        if (!options.smokeTest) {
            Zeal::Platform::ShowErrorDialog("Zeal Game Startup Error", error.what());
        }
        return 1;
    }
}
