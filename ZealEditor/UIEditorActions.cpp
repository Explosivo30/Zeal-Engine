#include "UIEditorActions.h"

#include "ActionRegistry.h"
#include "Editor.h"
#include "EditorPreferences.h"

#include <imgui.h>

namespace {

uint32_t EnsureCanvasParent(Editor& editor, uint32_t preferredParent) {
    if (preferredParent != 0) {
        const GameObject* cur = editor.scene.Find(preferredParent);
        int guard = 0;
        while (cur && guard++ < 64) {
            if (cur->uiCanvas) {
                return preferredParent;
            }
            cur = (cur->parent != 0) ? editor.scene.Find(cur->parent) : nullptr;
        }
    }

    for (const GameObject& obj : editor.scene.objects) {
        if (obj.uiCanvas) {
            return obj.id;
        }
    }

    GameObject canvas;
    canvas.name = "Canvas";
    canvas.mesh.clear();
    canvas.uiCanvas = UICanvasComponent{};
    return editor.scene.Add(std::move(canvas));
}

GameObject MakeBaseUIObject(const std::string& name, uint32_t parentId,
                            const glm::vec2& pos, const glm::vec2& size,
                            const glm::vec2& anchorMin = {0.5f, 0.5f},
                            const glm::vec2& anchorMax = {0.5f, 0.5f}) {
    GameObject obj;
    obj.name = name;
    obj.parent = parentId;
    obj.mesh.clear();
    RectTransformComponent rt;
    rt.anchorMin = anchorMin;
    rt.anchorMax = anchorMax;
    rt.pivot = {0.5f, 0.5f};
    rt.anchoredPosition = pos;
    rt.sizeDelta = size;
    obj.rectTransform = rt;
    return obj;
}

uint32_t BuildPauseMenuTemplate(Editor& editor) {
    GameObject canvas;
    canvas.name = "PauseMenuCanvas";
    canvas.mesh.clear();
    UICanvasComponent canvasComp;
    canvasComp.sortOrder = 10;
    canvasComp.blocksGameplayInput = true;
    canvas.uiCanvas = canvasComp;
    const uint32_t canvasId = editor.scene.Add(std::move(canvas));

    // Dimmed full-screen backdrop
    GameObject backdrop = MakeBaseUIObject("Backdrop", canvasId, {0.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f}, {1.0f, 1.0f});
    UIImageComponent bgImg;
    bgImg.color = {0.04f, 0.05f, 0.08f, 0.65f};
    backdrop.uiImage = bgImg;
    const uint32_t backdropId = editor.scene.Add(std::move(backdrop));

    // Centered menu card
    GameObject card = MakeBaseUIObject("MenuPanel", backdropId, {0.0f, 0.0f}, {460.0f, 440.0f});
    UIImageComponent cardImg;
    cardImg.color = {0.10f, 0.12f, 0.17f, 0.96f};
    cardImg.cornerRadius = 12.0f;
    cardImg.borderWidth = 1.5f;
    cardImg.borderColor = {0.35f, 0.45f, 0.62f, 0.45f};
    card.uiImage = cardImg;
    const uint32_t cardId = editor.scene.Add(std::move(card));

    GameObject title = MakeBaseUIObject("Title", cardId, {0.0f, -170.0f}, {380.0f, 48.0f});
    UITextComponent titleText;
    titleText.text = "PAUSED";
    titleText.fontSize = 34.0f;
    title.uiText = titleText;
    editor.scene.Add(std::move(title));

    auto addLabeledSlider = [&](const char* name, const char* label, float yPos, const char* settingKey, float val) {
        GameObject lbl = MakeBaseUIObject(std::string(name) + "Label", cardId, {-115.0f, yPos}, {160.0f, 30.0f});
        UITextComponent lt;
        lt.text = label;
        lt.fontSize = 18.0f;
        lt.alignment = UITextAlign::Left;
        lbl.uiText = lt;
        editor.scene.Add(std::move(lbl));

        GameObject sl = MakeBaseUIObject(name, cardId, {80.0f, yPos}, {200.0f, 26.0f});
        UISliderComponent sc;
        sc.minValue = 0.0f;
        sc.maxValue = 1.0f;
        sc.value = val;
        sc.settingKey = settingKey;
        sl.uiSlider = sc;
        editor.scene.Add(std::move(sl));
    };

    addLabeledSlider("MasterVolumeSlider", "Master Volume", -95.0f, "audio.master", 1.0f);
    addLabeledSlider("MusicVolumeSlider", "Music Volume", -45.0f, "audio.music", 0.8f);
    addLabeledSlider("SfxVolumeSlider", "SFX Volume", 5.0f, "audio.sfx", 1.0f);

    GameObject vsyncLbl = MakeBaseUIObject("VSyncLabel", cardId, {-115.0f, 55.0f}, {160.0f, 30.0f});
    UITextComponent vt;
    vt.text = "VSync";
    vt.fontSize = 18.0f;
    vt.alignment = UITextAlign::Left;
    vsyncLbl.uiText = vt;
    editor.scene.Add(std::move(vsyncLbl));

    GameObject vsyncToggle = MakeBaseUIObject("VSyncToggle", cardId, {-5.0f, 55.0f}, {28.0f, 28.0f});
    UIToggleComponent tc;
    tc.isOn = true;
    tc.settingKey = "video.vsync";
    vsyncToggle.uiToggle = tc;
    editor.scene.Add(std::move(vsyncToggle));

    auto addButton = [&](const char* name, const char* label, float yPos, const char* actionId) {
        GameObject btn = MakeBaseUIObject(name, cardId, {0.0f, yPos}, {280.0f, 44.0f});
        UIButtonComponent bc;
        bc.actionId = actionId;
        btn.uiButton = bc;
        UITextComponent bt;
        bt.text = label;
        bt.fontSize = 20.0f;
        btn.uiText = bt;
        editor.scene.Add(std::move(btn));
    };

    addButton("ResumeButton", "Resume Game", 125.0f, "ui.resume");
    addButton("QuickSaveButton", "Quick Save", 180.0f, "ui.quicksave");
    return canvasId;
}

} // namespace

uint32_t CreateUIWidgetObject(Editor& editor, UIWidgetPreset preset, uint32_t preferredParent) {
    editor.Remember("Create UI Element");

    uint32_t createdId = 0;
    if (preset == UIWidgetPreset::Canvas) {
        GameObject canvas;
        canvas.name = "Canvas";
        canvas.mesh.clear();
        canvas.uiCanvas = UICanvasComponent{};
        createdId = editor.scene.Add(std::move(canvas));
    } else if (preset == UIWidgetPreset::PauseMenuTemplate) {
        createdId = BuildPauseMenuTemplate(editor);
    } else {
        const uint32_t parentId = EnsureCanvasParent(editor, preferredParent);
        if (preset == UIWidgetPreset::Panel) {
            GameObject obj = MakeBaseUIObject("Panel", parentId, {0.0f, 0.0f}, {400.0f, 260.0f});
            UIImageComponent img;
            img.color = {0.10f, 0.12f, 0.16f, 0.85f};
            img.cornerRadius = 8.0f;
            obj.uiImage = img;
            createdId = editor.scene.Add(std::move(obj));
        } else if (preset == UIWidgetPreset::Image) {
            GameObject obj = MakeBaseUIObject("Image", parentId, {0.0f, 0.0f}, {160.0f, 160.0f});
            obj.uiImage = UIImageComponent{};
            createdId = editor.scene.Add(std::move(obj));
        } else if (preset == UIWidgetPreset::Text) {
            GameObject obj = MakeBaseUIObject("Text", parentId, {0.0f, 0.0f}, {260.0f, 44.0f});
            obj.uiText = UITextComponent{};
            createdId = editor.scene.Add(std::move(obj));
        } else if (preset == UIWidgetPreset::Button) {
            GameObject obj = MakeBaseUIObject("Button", parentId, {0.0f, 0.0f}, {220.0f, 48.0f});
            obj.uiButton = UIButtonComponent{};
            UITextComponent txt;
            txt.text = "Button";
            txt.fontSize = 20.0f;
            obj.uiText = txt;
            createdId = editor.scene.Add(std::move(obj));
        } else if (preset == UIWidgetPreset::Slider) {
            GameObject obj = MakeBaseUIObject("Slider", parentId, {0.0f, 0.0f}, {220.0f, 26.0f});
            obj.uiSlider = UISliderComponent{};
            createdId = editor.scene.Add(std::move(obj));
        } else if (preset == UIWidgetPreset::Toggle) {
            GameObject obj = MakeBaseUIObject("Toggle", parentId, {0.0f, 0.0f}, {28.0f, 28.0f});
            obj.uiToggle = UIToggleComponent{};
            createdId = editor.scene.Add(std::move(obj));
        }
    }

    if (createdId != 0) {
        editor.Selection().SelectSingle(createdId);
    }
    return createdId;
}

void RegisterUIEditorActions(ActionRegistry& actions, Editor& editor) {
    auto registerPreset = [&](const char* id, const char* en, const char* es, UIWidgetPreset preset) {
        actions.Register({id, en, es, "UI", "",
                          [&editor]() { return !editor.IsPlaying(); },
                          [&editor, preset]() { CreateUIWidgetObject(editor, preset, editor.Selection().Active()); }});
    };

    registerPreset("ui.create_canvas", "Create UI Canvas", "Crear Canvas UI", UIWidgetPreset::Canvas);
    registerPreset("ui.create_panel", "Create UI Panel", "Crear Panel UI", UIWidgetPreset::Panel);
    registerPreset("ui.create_image", "Create UI Image", "Crear Imagen UI", UIWidgetPreset::Image);
    registerPreset("ui.create_text", "Create UI Text", "Crear Texto UI", UIWidgetPreset::Text);
    registerPreset("ui.create_button", "Create UI Button", "Crear Botón UI", UIWidgetPreset::Button);
    registerPreset("ui.create_slider", "Create UI Slider", "Crear Slider UI", UIWidgetPreset::Slider);
    registerPreset("ui.create_toggle", "Create UI Toggle", "Crear Toggle UI", UIWidgetPreset::Toggle);
    registerPreset("ui.create_pause_menu", "Create Pause & Settings Menu", "Crear Menú de Pausa y Opciones",
                   UIWidgetPreset::PauseMenuTemplate);
}

void DrawUICreateSubmenu(Editor& editor, uint32_t parentId) {
    using namespace ZealUI;
    if (!ImGui::BeginMenu(TR("UI", "UI"))) {
        return;
    }
    if (ImGui::MenuItem(TR("Canvas", "Canvas"))) CreateUIWidgetObject(editor, UIWidgetPreset::Canvas, parentId);
    if (ImGui::MenuItem(TR("Panel", "Panel"))) CreateUIWidgetObject(editor, UIWidgetPreset::Panel, parentId);
    if (ImGui::MenuItem(TR("Image", "Imagen"))) CreateUIWidgetObject(editor, UIWidgetPreset::Image, parentId);
    if (ImGui::MenuItem(TR("Text", "Texto"))) CreateUIWidgetObject(editor, UIWidgetPreset::Text, parentId);
    if (ImGui::MenuItem(TR("Button", "Botón"))) CreateUIWidgetObject(editor, UIWidgetPreset::Button, parentId);
    if (ImGui::MenuItem(TR("Slider", "Slider"))) CreateUIWidgetObject(editor, UIWidgetPreset::Slider, parentId);
    if (ImGui::MenuItem(TR("Toggle", "Toggle"))) CreateUIWidgetObject(editor, UIWidgetPreset::Toggle, parentId);
    ImGui::Separator();
    if (ImGui::MenuItem(TR("Pause & Settings Menu", "Menú de Pausa y Opciones"))) {
        CreateUIWidgetObject(editor, UIWidgetPreset::PauseMenuTemplate, 0);
    }
    ImGui::EndMenu();
}
