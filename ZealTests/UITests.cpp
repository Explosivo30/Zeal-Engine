#include "../EngineRuntimeZeal/Audio.h"
#include "../EngineRuntimeZeal/ComponentReflection.h"
#include "../EngineRuntimeZeal/Platform.h"
#include "../EngineRuntimeZeal/SaveSystem.h"
#include "../EngineRuntimeZeal/Scene.h"
#include "../EngineRuntimeZeal/UIFont.h"
#include "../EngineRuntimeZeal/UISystem.h"

#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(std::string("UITests failed: ") + message);
    }
}

void TestSaveSystemAndSettings(const std::filesystem::path& dir) {
    Require(!Zeal::Platform::UserDataDirectory("ZealTestGame").empty(), "UserDataDirectory returns path");

    AudioEngine audio;
    Require(audio.Initialize(true), "Headless AudioEngine init for SaveSystem");

    SaveStore store(dir / "store");
    SaveSystem::Bind(&store, &audio);

    SaveData slot1;
    slot1.sceneKey = "Assets/Scenes/Level1.zealscene";
    slot1.summary = "Chapter 1";
    slot1.timestampUnix = 1000;
    slot1.SetInt("hp", 85);
    slot1.SetFloat("stamina", 0.65f);
    slot1.SetBool("hasKey", true);
    slot1.SetString("playerName", "Gemma");
    slot1.SetVector2("uiOffset", Vector2(12.0f, -8.0f));
    slot1.SetVector3("checkpoint", Vector3(4.5f, 1.0f, -9.25f));

    Require(SaveSystem::SaveSlot("slot1", slot1), "SaveSlot writes atomically");
    Require(SaveSystem::HasSlot("slot1"), "HasSlot finds saved slot");

    SaveData slot2;
    slot2.sceneKey = "Assets/Scenes/Level2.zealscene";
    slot2.summary = "Chapter 2";
    slot2.timestampUnix = 2000;
    Require(SaveSystem::SaveSlot("slot2", slot2), "SaveSlot writes second slot");

    const auto listed = SaveSystem::ListSlots();
    Require(listed.size() == 2 && listed[0].slotName == "slot2" && listed[1].slotName == "slot1",
            "ListSlots sorts newest first");

    const auto loaded = SaveSystem::LoadSlot("slot1");
    Require(loaded.has_value(), "LoadSlot reads slot1");
    Require(loaded->sceneKey == "Assets/Scenes/Level1.zealscene", "SaveData sceneKey");
    Require(loaded->GetInt("hp") == 85, "SaveData int");
    Require(std::abs(loaded->GetFloat("stamina") - 0.65f) < 1e-5f, "SaveData float");
    Require(loaded->GetBool("hasKey") == true, "SaveData bool");
    Require(loaded->GetString("playerName") == "Gemma", "SaveData string");
    Require(Vector2::Distance(loaded->GetVector2("uiOffset"), Vector2(12.0f, -8.0f)) < 1e-4f, "SaveData vec2");
    Require(Vector3::Distance(loaded->GetVector3("checkpoint"), Vector3(4.5f, 1.0f, -9.25f)) < 1e-4f, "SaveData vec3");

    GameSettings settings;
    settings.windowWidth = 1280;
    settings.windowHeight = 720;
    settings.fullscreen = true;
    settings.vsync = false;
    settings.fov = 75.0f;
    settings.masterVolume = 0.7f;
    settings.musicVolume = 0.4f;
    settings.sfxVolume = 0.9f;
    settings.voiceVolume = 0.85f;
    settings.mouseSensitivity = 0.25f;
    settings.invertY = true;
    settings.keyBindings["Jump"] = "Space";

    Require(SaveSystem::SaveSettings(settings), "SaveSettings writes settings.json");
    Require(std::abs(audio.GetBusVolume(AudioBus::Music) - 0.4f) < 1e-4f, "SaveSettings syncs AudioEngine bus");

    const GameSettings reloaded = store.LoadSettings();
    Require(reloaded.windowWidth == 1280 && reloaded.fullscreen && !reloaded.vsync, "GameSettings video roundtrip");
    Require(std::abs(reloaded.fov - 75.0f) < 1e-4f && std::abs(reloaded.musicVolume - 0.4f) < 1e-4f,
            "GameSettings audio/fov roundtrip");
    Require(reloaded.invertY && reloaded.keyBindings.at("Jump") == "Space", "GameSettings controls roundtrip");

    Require(SaveSystem::DeleteSlot("slot2") && !SaveSystem::HasSlot("slot2"), "DeleteSlot removes slot file");

    SaveSystem::Unbind();
    audio.Shutdown();
}

void TestUISystemLayoutInteractionAndSerialization(const std::filesystem::path& dir) {
    AudioEngine audio;
    Require(audio.Initialize(true), "Headless AudioEngine init for UI bindings");
    SaveStore store(dir / "ui_store");
    SaveSystem::Bind(&store, &audio);

    Scene scene;

    GameObject canvas;
    canvas.name = "HUDCanvas";
    canvas.mesh.clear();
    UICanvasComponent canvasComp;
    canvasComp.scaleMode = UICanvasScaleMode::ScaleWithScreenSize;
    canvasComp.referenceResolution = {1920.0f, 1080.0f};
    canvasComp.matchWidthOrHeight = 0.5f;
    canvasComp.sortOrder = 5;
    canvas.uiCanvas = canvasComp;
    const uint32_t canvasId = scene.Add(std::move(canvas));

    GameObject bar;
    bar.name = "HealthBar";
    bar.parent = canvasId;
    bar.mesh.clear();
    RectTransformComponent barRt;
    barRt.anchorMin = {0.0f, 0.0f};
    barRt.anchorMax = {0.0f, 0.0f};
    barRt.pivot = {0.0f, 0.0f};
    barRt.anchoredPosition = {20.0f, 20.0f};
    barRt.sizeDelta = {200.0f, 24.0f};
    bar.rectTransform = barRt;
    UIImageComponent barImg;
    barImg.fillMethod = UIFillMethod::Horizontal;
    barImg.fillAmount = 0.5f;
    barImg.cornerRadius = 4.0f;
    bar.uiImage = barImg;
    const uint32_t barId = scene.Add(std::move(bar));

    GameObject btn;
    btn.name = "PlayButton";
    btn.parent = canvasId;
    btn.mesh.clear();
    RectTransformComponent btnRt;
    btnRt.anchorMin = {0.5f, 0.5f};
    btnRt.anchorMax = {0.5f, 0.5f};
    btnRt.pivot = {0.5f, 0.5f};
    btnRt.anchoredPosition = {0.0f, 0.0f};
    btnRt.sizeDelta = {200.0f, 60.0f};
    btn.rectTransform = btnRt;
    UIButtonComponent btnComp;
    btnComp.actionId = "ui.resume";
    btn.uiButton = btnComp;
    UITextComponent btnText;
    btnText.text = "Resume";
    btnText.fontSize = 22.0f;
    btn.uiText = btnText;
    const uint32_t btnId = scene.Add(std::move(btn));

    GameObject slider;
    slider.name = "MusicSlider";
    slider.parent = canvasId;
    slider.mesh.clear();
    RectTransformComponent slRt;
    slRt.anchorMin = {0.5f, 0.5f};
    slRt.anchorMax = {0.5f, 0.5f};
    slRt.pivot = {0.5f, 0.5f};
    slRt.anchoredPosition = {0.0f, 100.0f};
    slRt.sizeDelta = {200.0f, 24.0f};
    slider.rectTransform = slRt;
    UISliderComponent slComp;
    slComp.minValue = 0.0f;
    slComp.maxValue = 1.0f;
    slComp.value = 0.5f;
    slComp.settingKey = "audio.music";
    slider.uiSlider = slComp;
    const uint32_t sliderId = scene.Add(std::move(slider));

    GameObject toggle;
    toggle.name = "VSyncToggle";
    toggle.parent = canvasId;
    toggle.mesh.clear();
    RectTransformComponent togRt;
    togRt.anchorMin = {0.5f, 0.5f};
    togRt.anchorMax = {0.5f, 0.5f};
    togRt.pivot = {0.5f, 0.5f};
    togRt.anchoredPosition = {0.0f, 160.0f};
    togRt.sizeDelta = {30.0f, 30.0f};
    toggle.rectTransform = togRt;
    UIToggleComponent togComp;
    togComp.isOn = true;
    togComp.settingKey = "video.vsync";
    toggle.uiToggle = togComp;
    const uint32_t toggleId = scene.Add(std::move(toggle));

    UISystem ui;
    GameUI::Bind(&ui, &scene);

    // Evaluate layout at exact reference resolution (1920x1080 -> scale 1.0)
    UIInputState idle{};
    ui.Update(scene, 1920.0f, 1080.0f, idle, true);
    const auto btnRect = ui.GetScreenRect(btnId);
    Require(btnRect.has_value(), "Button has computed screen rect");
    Require(std::abs(btnRect->x - 860.0f) < 1e-2f && std::abs(btnRect->y - 510.0f) < 1e-2f,
            "Centered RectTransform resolves accurately");
    Require(!ui.DrawList().empty(), "UISystem emits draw commands");

    // Click button via pointer press + release
    UIInputState press{};
    press.pointerValid = true;
    press.mouseX = 960.0f;
    press.mouseY = 540.0f;
    press.mouseDown = true;
    press.mousePressed = true;
    ui.Update(scene, 1920.0f, 1080.0f, press, true);
    Require(GameUI::IsHovered(btnId) && GameUI::WantsMouseCapture(), "Button hover captures mouse");

    UIInputState release{};
    release.pointerValid = true;
    release.mouseX = 960.0f;
    release.mouseY = 540.0f;
    release.mouseReleased = true;
    ui.Update(scene, 1920.0f, 1080.0f, release, true);
    Require(GameUI::WasClicked(btnId), "Button click fires on release");
    Require(ui.TriggeredActions().size() == 1 && ui.TriggeredActions()[0] == "ui.resume",
            "Button actionId recorded on click");

    // Drag music slider to 75% and verify setting sync to AudioEngine
    const auto slRect = ui.GetScreenRect(sliderId);
    Require(slRect.has_value(), "Slider has screen rect");
    UIInputState drag{};
    drag.pointerValid = true;
    drag.mouseX = slRect->x + slRect->width * 0.75f;
    drag.mouseY = slRect->y + slRect->height * 0.5f;
    drag.mouseDown = true;
    drag.mousePressed = true;
    ui.Update(scene, 1920.0f, 1080.0f, drag, true);
    Require(GameUI::ValueChanged(sliderId), "Slider reports ValueChanged");
    Require(std::abs(GameUI::GetSliderValue(sliderId) - 0.75f) < 0.02f, "Slider value tracks pointer");
    Require(std::abs(audio.GetBusVolume(AudioBus::Music) - 0.75f) < 0.02f, "Slider settingKey updates AudioEngine");

    UIInputState endDrag{};
    endDrag.pointerValid = true;
    endDrag.mouseX = drag.mouseX;
    endDrag.mouseY = drag.mouseY;
    endDrag.mouseReleased = true;
    ui.Update(scene, 1920.0f, 1080.0f, endDrag, true);

    // Click toggle to flip vsync setting
    const auto togRect = ui.GetScreenRect(toggleId);
    Require(togRect.has_value(), "Toggle has screen rect");
    UIInputState togPress{};
    togPress.pointerValid = true;
    togPress.mouseX = togRect->x + togRect->width * 0.5f;
    togPress.mouseY = togRect->y + togRect->height * 0.5f;
    togPress.mouseDown = true;
    togPress.mousePressed = true;
    ui.Update(scene, 1920.0f, 1080.0f, togPress, true);
    togPress.mouseDown = false;
    togPress.mousePressed = false;
    togPress.mouseReleased = true;
    ui.Update(scene, 1920.0f, 1080.0f, togPress, true);
    Require(!GameUI::GetToggleValue(toggleId) && !SaveSystem::ActiveSettings().vsync,
            "Toggle flips state and updates GameSettings");

    // GameUI script facade mutations (including layout, focus, visibility, interactable)
    GameUI::SetText(btnId, "Continue");
    GameUI::SetFillAmount(barId, 0.25f);
    GameUI::SetPosition(btnId, {12.0f, -24.0f});
    GameUI::SetSize(btnId, {320.0f, 64.0f});
    GameUI::SetInteractable(btnId, false);
    GameUI::SetFocused(sliderId);
    Require(GameUI::GetText(btnId) == "Continue", "GameUI::SetText mutates UITextComponent");
    Require(std::abs(scene.Find(barId)->uiImage->fillAmount - 0.25f) < 1e-5f, "GameUI::SetFillAmount mutates fill");
    Require(std::abs(GameUI::GetPosition(btnId).x - 12.0f) < 1e-4f &&
            std::abs(GameUI::GetPosition(btnId).y + 24.0f) < 1e-4f, "GameUI::SetPosition/GetPosition roundtrip");
    Require(std::abs(GameUI::GetSize(btnId).x - 320.0f) < 1e-4f &&
            std::abs(GameUI::GetSize(btnId).y - 64.0f) < 1e-4f, "GameUI::SetSize/GetSize roundtrip");
    Require(!GameUI::IsInteractable(btnId), "GameUI::SetInteractable disables button");
    Require(GameUI::GetFocused() == sliderId, "GameUI::SetFocused/GetFocused roundtrip");
    GameUI::SetInteractable(btnId, true);
    Require(ui.PickTopmost(960.0f, 540.0f) != 0, "UISystem::PickTopmost finds visible UI element");

    // Verify toggling fullscreen OFF demotes WindowMode::Fullscreen back to Windowed
    {
        GameSettings fs = SaveSystem::ActiveSettings();
        fs.windowMode = WindowMode::Fullscreen;
        fs.fullscreen = true;
        SaveSystem::ApplySettings(fs);
        Require(SaveSystem::ActiveSettings().fullscreen &&
                SaveSystem::ActiveSettings().windowMode == WindowMode::Fullscreen, "Fullscreen enabled");
        fs = SaveSystem::ActiveSettings();
        fs.fullscreen = false;
        SaveSystem::ApplySettings(fs);
        Require(!SaveSystem::ActiveSettings().fullscreen &&
                SaveSystem::ActiveSettings().windowMode == WindowMode::Windowed,
                "Disabling fullscreen flag demotes WindowMode back to Windowed");
    }

    // Scene JSON serialization round-trip for all UI components
    const std::filesystem::path sceneFile = dir / "ui_scene.zealscene";
    scene.Save(sceneFile);
    const Scene loadedScene = Scene::Load(sceneFile);
    const GameObject* loadedCanvas = loadedScene.Find(canvasId);
    const GameObject* loadedBtn = loadedScene.Find(btnId);
    const GameObject* loadedSlider = loadedScene.Find(sliderId);
    const GameObject* loadedToggle = loadedScene.Find(toggleId);
    const GameObject* loadedBar = loadedScene.Find(barId);
    Require(loadedCanvas && loadedCanvas->uiCanvas && loadedCanvas->uiCanvas->sortOrder == 5, "UICanvas JSON roundtrip");
    Require(loadedBar && loadedBar->uiImage && loadedBar->uiImage->fillMethod == UIFillMethod::Horizontal,
            "UIImage JSON roundtrip");
    Require(loadedBtn && loadedBtn->uiButton && loadedBtn->uiText && loadedBtn->uiText->text == "Continue",
            "UIButton/UIText JSON roundtrip");
    Require(loadedSlider && loadedSlider->uiSlider && loadedSlider->uiSlider->settingKey == "audio.music",
            "UISlider JSON roundtrip");
    Require(loadedToggle && loadedToggle->uiToggle && !loadedToggle->uiToggle->isOn, "UIToggle JSON roundtrip");

    // ComponentReflection sanity check on UI components
    FieldCaptureVisitor capture;
    UITextComponent sampleText;
    sampleText.text = "Hello";
    ReflectComponent(capture, sampleText);
    Require(capture.captured.count("text") > 0 && capture.captured.count("fontSize") > 0,
            "ComponentReflection exposes UIText fields");

    // UIFont UTF-8 decoding and Spanish/Latin-1 glyph atlas checks
    {
        const std::string spanish = "M\xC3\xBAsica / Men\xC3\xBA / \xC2\xBF" "Continuar? / Espa\xC3\xB1ol";
        std::size_t cursor = 0;
        std::vector<std::uint32_t> cps;
        while (cursor < spanish.size()) {
            cps.push_back(UIFont::DecodeUtf8Next(spanish, cursor));
        }
        Require(std::find(cps.begin(), cps.end(), 0x00FAu) != cps.end(), "UTF-8 decodes 'u acute'");
        Require(std::find(cps.begin(), cps.end(), 0x00F1u) != cps.end(), "UTF-8 decodes 'n tilde'");
        Require(std::find(cps.begin(), cps.end(), 0x00BFu) != cps.end(), "UTF-8 decodes inverted question mark");

        UIFont sysFont;
        Require(sysFont.LoadDefault(36.0f), "UIFont::LoadDefault succeeds");
        Require(sysFont.MeasureWidth(spanish, 24.0f) > 50.0f, "UIFont measures UTF-8 Spanish string");
        if (sysFont.BaseSize() > 20.0f) {
            Require(sysFont.HasGlyph(0x00FAu) && sysFont.HasGlyph(0x00F1u) && sysFont.HasGlyph(0x00BFu),
                    "TTF atlas contains Spanish Latin-1 glyphs");
        }
    }

    // UIFont fallback measurement works headlessly without GL context
    UIFont font;
    font.LoadFallbackBitmap();
    Require(font.IsLoaded() && font.MeasureWidth("Zeal HUD", 24.0f) > 10.0f, "UIFont fallback measures text");

    GameUI::Unbind();
    SaveSystem::Unbind();
    audio.Shutdown();
}

} // namespace

void RunUITests(const std::filesystem::path& tempRoot) {
    std::filesystem::create_directories(tempRoot);
    TestSaveSystemAndSettings(tempRoot);
    TestUISystemLayoutInteractionAndSerialization(tempRoot);
}
