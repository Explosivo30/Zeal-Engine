#include "UISystem.h"

#include "SaveSystem.h"
#include "Scene.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace {

UISystem* g_boundSystem = nullptr;
Scene* g_boundScene = nullptr;

float ComputeCanvasScale(const UICanvasComponent& canvas, float viewportWidth, float viewportHeight) {
    if (canvas.scaleMode == UICanvasScaleMode::ConstantPixelSize) {
        return 1.0f;
    }
    const float refW = std::max(1.0f, canvas.referenceResolution.x);
    const float refH = std::max(1.0f, canvas.referenceResolution.y);
    const float logW = std::log2(std::max(1.0f, viewportWidth) / refW);
    const float logH = std::log2(std::max(1.0f, viewportHeight) / refH);
    const float t = std::clamp(canvas.matchWidthOrHeight, 0.0f, 1.0f);
    return std::pow(2.0f, logW * (1.0f - t) + logH * t);
}

// Computes screen-space rectangle from parent rect and Unity-style RectTransform anchors
UIRect ResolveRectTransform(const UIRect& parent, const RectTransformComponent& rt, float scale) {
    const float anchorLeft = parent.x + parent.width * rt.anchorMin.x;
    const float anchorTop = parent.y + parent.height * rt.anchorMin.y;
    const float anchorRight = parent.x + parent.width * rt.anchorMax.x;
    const float anchorBottom = parent.y + parent.height * rt.anchorMax.y;

    const float baseW = anchorRight - anchorLeft;
    const float baseH = anchorBottom - anchorTop;
    const float width = std::max(0.0f, baseW + rt.sizeDelta.x * scale);
    const float height = std::max(0.0f, baseH + rt.sizeDelta.y * scale);

    const float pivotRefX = anchorLeft + baseW * rt.pivot.x;
    const float pivotRefY = anchorTop + baseH * rt.pivot.y;

    UIRect out;
    out.x = pivotRefX + rt.anchoredPosition.x * scale - width * rt.pivot.x;
    out.y = pivotRefY + rt.anchoredPosition.y * scale - height * rt.pivot.y;
    out.width = width;
    out.height = height;
    return out;
}

void SyncSliderFromSettings(UISliderComponent& slider) {
    if (slider.settingKey.empty()) {
        return;
    }
    const GameSettings& s = SaveSystem::ActiveSettings();
    if (slider.settingKey == "audio.master") slider.value = s.masterVolume;
    else if (slider.settingKey == "audio.sfx") slider.value = s.sfxVolume;
    else if (slider.settingKey == "audio.music") slider.value = s.musicVolume;
    else if (slider.settingKey == "audio.voice") slider.value = s.voiceVolume;
    else if (slider.settingKey == "video.fov") slider.value = s.fov;
    else if (slider.settingKey == "video.renderScale") slider.value = s.renderScale;
    else if (slider.settingKey == "controls.sensitivity") slider.value = s.mouseSensitivity;
    slider.value = std::clamp(slider.value, slider.minValue, slider.maxValue);
}

void PushSliderToSettings(const UISliderComponent& slider) {
    if (slider.settingKey.empty()) {
        return;
    }
    GameSettings s = SaveSystem::ActiveSettings();
    bool matched = true;
    if (slider.settingKey == "audio.master") s.masterVolume = slider.value;
    else if (slider.settingKey == "audio.sfx") s.sfxVolume = slider.value;
    else if (slider.settingKey == "audio.music") s.musicVolume = slider.value;
    else if (slider.settingKey == "audio.voice") s.voiceVolume = slider.value;
    else if (slider.settingKey == "video.fov") s.fov = slider.value;
    else if (slider.settingKey == "video.renderScale") s.renderScale = slider.value;
    else if (slider.settingKey == "controls.sensitivity") s.mouseSensitivity = slider.value;
    else matched = false;

    if (matched) {
        SaveSystem::SaveSettings(s);
    }
}

void SyncToggleFromSettings(UIToggleComponent& toggle) {
    if (toggle.settingKey.empty()) {
        return;
    }
    const GameSettings& s = SaveSystem::ActiveSettings();
    if (toggle.settingKey == "video.vsync") toggle.isOn = s.vsync;
    else if (toggle.settingKey == "video.fullscreen") toggle.isOn = s.fullscreen;
    else if (toggle.settingKey == "controls.invertY") toggle.isOn = s.invertY;
}

void PushToggleToSettings(const UIToggleComponent& toggle) {
    if (toggle.settingKey.empty()) {
        return;
    }
    GameSettings s = SaveSystem::ActiveSettings();
    bool matched = true;
    if (toggle.settingKey == "video.vsync") s.vsync = toggle.isOn;
    else if (toggle.settingKey == "video.fullscreen") s.fullscreen = toggle.isOn;
    else if (toggle.settingKey == "controls.invertY") s.invertY = toggle.isOn;
    else matched = false;

    if (matched) {
        SaveSystem::SaveSettings(s);
    }
}

bool IsInteractiveWidget(const GameObject& obj) {
    if (obj.uiButton && obj.uiButton->enabled && obj.uiButton->interactable) return true;
    if (obj.uiSlider && obj.uiSlider->enabled && obj.uiSlider->interactable) return true;
    if (obj.uiToggle && obj.uiToggle->enabled && obj.uiToggle->interactable) return true;
    return false;
}

} // namespace

void UISystem::Clear() {
    drawCommands.clear();
    screenRects.clear();
    clickedIds.clear();
    changedIds.clear();
    triggeredActions.clear();
    hoveredId = 0;
    pressedId = 0;
    draggingSliderId = 0;
    focusedId = 0;
    wantsMouseCapture = false;
}

void UISystem::Update(Scene& scene,
                      float viewportWidth,
                      float viewportHeight,
                      const UIInputState& input,
                      bool interactive) {
    drawCommands.clear();
    screenRects.clear();
    clickedIds.clear();
    changedIds.clear();
    triggeredActions.clear();
    wantsMouseCapture = false;

    if (viewportWidth <= 0.0f || viewportHeight <= 0.0f) {
        return;
    }

    // Group children by parent ID so hierarchy traversal stays O(N)
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> childrenByParent;
    std::vector<std::uint32_t> canvases;
    for (const GameObject& obj : scene.objects) {
        if (obj.parent != 0) {
            childrenByParent[obj.parent].push_back(obj.id);
        }
        if (obj.uiCanvas && obj.uiCanvas->enabled && scene.IsVisible(obj.id)) {
            canvases.push_back(obj.id);
        }
    }

    if (canvases.empty()) {
        hoveredId = 0;
        pressedId = 0;
        draggingSliderId = 0;
        return;
    }

    std::stable_sort(canvases.begin(), canvases.end(), [&](std::uint32_t a, std::uint32_t b) {
        const GameObject* oa = scene.Find(a);
        const GameObject* ob = scene.Find(b);
        const int sa = (oa && oa->uiCanvas) ? oa->uiCanvas->sortOrder : 0;
        const int sb = (ob && ob->uiCanvas) ? ob->uiCanvas->sortOrder : 0;
        return sa < sb;
    });

    struct LayoutNode {
        std::uint32_t id = 0;
        UIRect rect;
        float scale = 1.0f;
    };

    std::vector<LayoutNode> orderedNodes;
    std::vector<std::uint32_t> focusables;

    const UIRect viewportRect{0.0f, 0.0f, viewportWidth, viewportHeight};

    std::function<void(std::uint32_t, const UIRect&, float)> visitSubtree =
        [&](std::uint32_t id, const UIRect& parentRect, float scale) {
            const GameObject* obj = scene.Find(id);
            if (!obj || !scene.IsVisible(id)) {
                return;
            }
            UIRect currentRect = parentRect;
            if (obj->rectTransform) {
                currentRect = ResolveRectTransform(parentRect, *obj->rectTransform, scale);
            }
            screenRects[id] = currentRect;
            orderedNodes.push_back({id, currentRect, scale});
            if (IsInteractiveWidget(*obj)) {
                focusables.push_back(id);
            }

            const auto it = childrenByParent.find(id);
            if (it != childrenByParent.end()) {
                for (std::uint32_t childId : it->second) {
                    visitSubtree(childId, currentRect, scale);
                }
            }
        };

    for (std::uint32_t canvasId : canvases) {
        const GameObject* canvasObj = scene.Find(canvasId);
        if (!canvasObj || !canvasObj->uiCanvas) {
            continue;
        }
        if (interactive && canvasObj->uiCanvas->blocksGameplayInput) {
            wantsMouseCapture = true;
        }
        const float scale = ComputeCanvasScale(*canvasObj->uiCanvas, viewportWidth, viewportHeight);
        screenRects[canvasId] = viewportRect;
        const auto it = childrenByParent.find(canvasId);
        if (it != childrenByParent.end()) {
            for (std::uint32_t childId : it->second) {
                visitSubtree(childId, viewportRect, scale);
            }
        }
    }

    // Sync bound settings widgets before handling interaction so external changes reflect immediately
    if (interactive) {
        for (const LayoutNode& node : orderedNodes) {
            GameObject* obj = scene.Find(node.id);
            if (!obj) continue;
            if (obj->uiSlider && obj->uiSlider->enabled && draggingSliderId != node.id) {
                SyncSliderFromSettings(*obj->uiSlider);
            }
            if (obj->uiToggle && obj->uiToggle->enabled) {
                SyncToggleFromSettings(*obj->uiToggle);
            }
        }
    }

    // Reverse hit-test so frontmost UI element receives pointer events
    std::uint32_t topHitId = 0;
    bool hitAnyRaycastTarget = false;
    if (interactive && input.pointerValid) {
        for (auto it = orderedNodes.rbegin(); it != orderedNodes.rend(); ++it) {
            if (!it->rect.Contains(input.mouseX, input.mouseY)) {
                continue;
            }
            const GameObject* obj = scene.Find(it->id);
            if (!obj) continue;
            if (IsInteractiveWidget(*obj)) {
                topHitId = it->id;
                hitAnyRaycastTarget = true;
                break;
            }
            if (obj->uiImage && obj->uiImage->enabled && obj->uiImage->raycastTarget) {
                hitAnyRaycastTarget = true;
                break;
            }
        }
    }

    hoveredId = topHitId;
    if (hitAnyRaycastTarget || draggingSliderId != 0 || pressedId != 0) {
        wantsMouseCapture = true;
    }

    // Keyboard/gamepad focus navigation across interactive widgets
    if (interactive && !focusables.empty()) {
        auto focusIt = std::find(focusables.begin(), focusables.end(), focusedId);
        if (input.navNext) {
            if (focusIt == focusables.end() || (focusIt + 1) == focusables.end()) {
                focusedId = focusables.front();
            } else {
                focusedId = *(focusIt + 1);
            }
        } else if (input.navPrev) {
            if (focusIt == focusables.end() || focusIt == focusables.begin()) {
                focusedId = focusables.back();
            } else {
                focusedId = *(focusIt - 1);
            }
        }
    } else if (focusables.empty()) {
        focusedId = 0;
    }

    // Process pointer and keyboard interaction
    if (interactive) {
        if (input.mousePressed) {
            pressedId = hoveredId;
            if (hoveredId != 0) {
                focusedId = hoveredId;
                GameObject* hitObj = scene.Find(hoveredId);
                if (hitObj && hitObj->uiSlider && hitObj->uiSlider->enabled && hitObj->uiSlider->interactable) {
                    draggingSliderId = hoveredId;
                }
            }
        }

        if (draggingSliderId != 0 && input.mouseDown && input.pointerValid) {
            GameObject* sliderObj = scene.Find(draggingSliderId);
            const auto rectIt = screenRects.find(draggingSliderId);
            if (sliderObj && sliderObj->uiSlider && rectIt != screenRects.end() && rectIt->second.width > 1.0f) {
                UISliderComponent& s = *sliderObj->uiSlider;
                const float norm = std::clamp((input.mouseX - rectIt->second.x) / rectIt->second.width, 0.0f, 1.0f);
                float nextVal = s.minValue + norm * (s.maxValue - s.minValue);
                if (s.wholeNumbers) {
                    nextVal = std::round(nextVal);
                }
                nextVal = std::clamp(nextVal, s.minValue, s.maxValue);
                if (std::abs(nextVal - s.value) > 1e-5f) {
                    s.value = nextVal;
                    changedIds.insert(draggingSliderId);
                    PushSliderToSettings(s);
                }
            }
        }

        if (input.mouseReleased) {
            if (pressedId != 0 && pressedId == hoveredId) {
                GameObject* obj = scene.Find(pressedId);
                if (obj) {
                    if (obj->uiButton && obj->uiButton->enabled && obj->uiButton->interactable) {
                        clickedIds.insert(pressedId);
                        if (!obj->uiButton->actionId.empty()) {
                            triggeredActions.push_back(obj->uiButton->actionId);
                        }
                    }
                    if (obj->uiToggle && obj->uiToggle->enabled && obj->uiToggle->interactable) {
                        obj->uiToggle->isOn = !obj->uiToggle->isOn;
                        clickedIds.insert(pressedId);
                        changedIds.insert(pressedId);
                        PushToggleToSettings(*obj->uiToggle);
                    }
                }
            }
            pressedId = 0;
            draggingSliderId = 0;
        }

        // Keyboard submit / left-right slider adjustment on focused widget
        if (focusedId != 0) {
            GameObject* focusObj = scene.Find(focusedId);
            if (focusObj) {
                if (input.navSubmit) {
                    if (focusObj->uiButton && focusObj->uiButton->enabled && focusObj->uiButton->interactable) {
                        clickedIds.insert(focusedId);
                        if (!focusObj->uiButton->actionId.empty()) {
                            triggeredActions.push_back(focusObj->uiButton->actionId);
                        }
                    } else if (focusObj->uiToggle && focusObj->uiToggle->enabled && focusObj->uiToggle->interactable) {
                        focusObj->uiToggle->isOn = !focusObj->uiToggle->isOn;
                        clickedIds.insert(focusedId);
                        changedIds.insert(focusedId);
                        PushToggleToSettings(*focusObj->uiToggle);
                    }
                }
                if ((input.navLeft || input.navRight) && focusObj->uiSlider &&
                    focusObj->uiSlider->enabled && focusObj->uiSlider->interactable) {
                    UISliderComponent& s = *focusObj->uiSlider;
                    const float step = s.wholeNumbers ? 1.0f : (s.maxValue - s.minValue) * 0.05f;
                    const float delta = input.navRight ? step : -step;
                    const float nextVal = std::clamp(s.value + delta, s.minValue, s.maxValue);
                    if (std::abs(nextVal - s.value) > 1e-5f) {
                        s.value = nextVal;
                        changedIds.insert(focusedId);
                        PushSliderToSettings(s);
                    }
                }
            }
        }
    } else {
        pressedId = 0;
        draggingSliderId = 0;
    }

    // Emit ordered 2D draw commands back-to-front
    for (const LayoutNode& node : orderedNodes) {
        const GameObject* obj = scene.Find(node.id);
        if (!obj) continue;

        glm::vec4 buttonTint{1.0f};
        bool hasButtonTint = false;
        if (obj->uiButton && obj->uiButton->enabled) {
            const UIButtonComponent& b = *obj->uiButton;
            hasButtonTint = true;
            if (!b.interactable) buttonTint = b.disabledColor;
            else if (pressedId == node.id) buttonTint = b.pressedColor;
            else if (hoveredId == node.id || focusedId == node.id) buttonTint = b.hoverColor;
            else buttonTint = b.normalColor;
        }

        if (obj->uiImage && obj->uiImage->enabled) {
            const UIImageComponent& img = *obj->uiImage;
            UIDrawCommand cmd;
            cmd.rect = node.rect;
            cmd.color = hasButtonTint ? (img.color * buttonTint) : img.color;
            cmd.borderColor = img.borderColor;
            cmd.cornerRadius = img.cornerRadius * node.scale;
            cmd.borderWidth = img.borderWidth * node.scale;
            cmd.texture = img.texture;

            const float fill = std::clamp(img.fillAmount, 0.0f, 1.0f);
            if (img.fillMethod == UIFillMethod::Horizontal) {
                cmd.rect.width *= fill;
                cmd.uvRect.z = fill;
            } else if (img.fillMethod == UIFillMethod::Vertical) {
                const float filledH = cmd.rect.height * fill;
                cmd.rect.y += (cmd.rect.height - filledH);
                cmd.rect.height = filledH;
                cmd.uvRect.y = 1.0f - fill;
            }

            if (cmd.rect.width > 0.0f && cmd.rect.height > 0.0f) {
                drawCommands.push_back(std::move(cmd));
            }
        } else if (hasButtonTint) {
            // Draw default button plate even when no separate UIImageComponent is attached
            UIDrawCommand cmd;
            cmd.rect = node.rect;
            cmd.color = buttonTint;
            cmd.cornerRadius = 6.0f * node.scale;
            cmd.borderWidth = (focusedId == node.id ? 2.0f : 1.0f) * node.scale;
            cmd.borderColor = (focusedId == node.id)
                ? glm::vec4(0.42f, 0.76f, 1.0f, 0.95f)
                : glm::vec4(1.0f, 1.0f, 1.0f, 0.16f);
            drawCommands.push_back(std::move(cmd));
        }

        if (obj->uiSlider && obj->uiSlider->enabled) {
            const UISliderComponent& s = *obj->uiSlider;
            const float range = std::max(1e-5f, s.maxValue - s.minValue);
            const float norm = std::clamp((s.value - s.minValue) / range, 0.0f, 1.0f);
            const float trackH = std::max(4.0f * node.scale, node.rect.height * 0.34f);
            const float trackY = node.rect.y + (node.rect.height - trackH) * 0.5f;

            UIDrawCommand track;
            track.rect = {node.rect.x, trackY, node.rect.width, trackH};
            track.color = s.trackColor;
            track.cornerRadius = trackH * 0.5f;
            drawCommands.push_back(track);

            if (norm > 0.0f) {
                UIDrawCommand fillCmd;
                fillCmd.rect = {node.rect.x, trackY, node.rect.width * norm, trackH};
                fillCmd.color = s.fillColor;
                fillCmd.cornerRadius = trackH * 0.5f;
                drawCommands.push_back(fillCmd);
            }

            const float handleSize = std::max(12.0f * node.scale, node.rect.height * 0.85f);
            UIDrawCommand handle;
            handle.rect = {
                node.rect.x + node.rect.width * norm - handleSize * 0.5f,
                node.rect.y + (node.rect.height - handleSize) * 0.5f,
                handleSize,
                handleSize
            };
            handle.color = (hoveredId == node.id || draggingSliderId == node.id)
                ? glm::vec4(1.0f)
                : s.handleColor;
            handle.cornerRadius = handleSize * 0.5f;
            drawCommands.push_back(handle);
        }

        if (obj->uiToggle && obj->uiToggle->enabled) {
            const UIToggleComponent& tog = *obj->uiToggle;
            const float boxSize = std::min(node.rect.width, node.rect.height);
            const float boxY = node.rect.y + (node.rect.height - boxSize) * 0.5f;

            UIDrawCommand box;
            box.rect = {node.rect.x, boxY, boxSize, boxSize};
            box.color = tog.isOn ? tog.onColor : tog.offColor;
            box.cornerRadius = 5.0f * node.scale;
            box.borderWidth = 1.5f * node.scale;
            box.borderColor = glm::vec4(1.0f, 1.0f, 1.0f, 0.25f);
            drawCommands.push_back(box);

            if (tog.isOn) {
                const float inset = boxSize * 0.26f;
                UIDrawCommand check;
                check.rect = {node.rect.x + inset, boxY + inset, boxSize - inset * 2.0f, boxSize - inset * 2.0f};
                check.color = tog.checkColor;
                check.cornerRadius = 3.0f * node.scale;
                drawCommands.push_back(check);
            }
        }

        if (obj->uiText && obj->uiText->enabled && !obj->uiText->text.empty()) {
            const UITextComponent& t = *obj->uiText;
            UIDrawCommand textCmd;
            textCmd.rect = node.rect;
            textCmd.color = t.color;
            textCmd.isText = true;
            textCmd.text = t.text;
            textCmd.fontAsset = t.fontAsset;
            textCmd.fontSize = std::max(6.0f, t.fontSize * node.scale);
            textCmd.alignment = t.alignment;
            textCmd.wordWrap = t.wordWrap;
            drawCommands.push_back(std::move(textCmd));
        }
    }
}

std::optional<UIRect> UISystem::GetScreenRect(std::uint32_t objectId) const {
    const auto it = screenRects.find(objectId);
    if (it == screenRects.end()) {
        return std::nullopt;
    }
    return it->second;
}

bool UISystem::WasClicked(std::uint32_t objectId) const {
    return clickedIds.count(objectId) > 0;
}

bool UISystem::ValueChanged(std::uint32_t objectId) const {
    return changedIds.count(objectId) > 0;
}

bool UISystem::IsHovered(std::uint32_t objectId) const {
    return hoveredId == objectId && objectId != 0;
}

namespace GameUI {

void Bind(UISystem* system, Scene* scene) {
    g_boundSystem = system;
    g_boundScene = scene;
}

void Unbind() {
    g_boundSystem = nullptr;
    g_boundScene = nullptr;
}

bool WasClicked(std::uint32_t objectId) {
    return g_boundSystem ? g_boundSystem->WasClicked(objectId) : false;
}

bool ValueChanged(std::uint32_t objectId) {
    return g_boundSystem ? g_boundSystem->ValueChanged(objectId) : false;
}

bool IsHovered(std::uint32_t objectId) {
    return g_boundSystem ? g_boundSystem->IsHovered(objectId) : false;
}

bool WantsMouseCapture() {
    return g_boundSystem ? g_boundSystem->WantsMouseCapture() : false;
}

void SetText(std::uint32_t objectId, const std::string& text) {
    if (!g_boundScene) return;
    if (GameObject* obj = g_boundScene->Find(objectId); obj && obj->uiText) {
        obj->uiText->text = text;
    }
}

std::string GetText(std::uint32_t objectId) {
    if (!g_boundScene) return {};
    if (const GameObject* obj = g_boundScene->Find(objectId); obj && obj->uiText) {
        return obj->uiText->text;
    }
    return {};
}

void SetImageColor(std::uint32_t objectId, const glm::vec4& color) {
    if (!g_boundScene) return;
    if (GameObject* obj = g_boundScene->Find(objectId); obj && obj->uiImage) {
        obj->uiImage->color = color;
    }
}

void SetFillAmount(std::uint32_t objectId, float amount) {
    if (!g_boundScene) return;
    if (GameObject* obj = g_boundScene->Find(objectId); obj && obj->uiImage) {
        obj->uiImage->fillAmount = std::clamp(amount, 0.0f, 1.0f);
    }
}

float GetSliderValue(std::uint32_t objectId) {
    if (!g_boundScene) return 0.0f;
    if (const GameObject* obj = g_boundScene->Find(objectId); obj && obj->uiSlider) {
        return obj->uiSlider->value;
    }
    return 0.0f;
}

void SetSliderValue(std::uint32_t objectId, float value) {
    if (!g_boundScene) return;
    if (GameObject* obj = g_boundScene->Find(objectId); obj && obj->uiSlider) {
        obj->uiSlider->value = std::clamp(value, obj->uiSlider->minValue, obj->uiSlider->maxValue);
    }
}

bool GetToggleValue(std::uint32_t objectId) {
    if (!g_boundScene) return false;
    if (const GameObject* obj = g_boundScene->Find(objectId); obj && obj->uiToggle) {
        return obj->uiToggle->isOn;
    }
    return false;
}

void SetToggleValue(std::uint32_t objectId, bool isOn) {
    if (!g_boundScene) return;
    if (GameObject* obj = g_boundScene->Find(objectId); obj && obj->uiToggle) {
        obj->uiToggle->isOn = isOn;
    }
}

void SetCanvasVisible(std::uint32_t canvasId, bool visible) {
    if (!g_boundScene) return;
    if (GameObject* obj = g_boundScene->Find(canvasId)) {
        obj->visible = visible;
    }
}

} // namespace GameUI
