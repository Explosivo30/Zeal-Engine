#include "UISerialization.h"

#include "Scene.h"

#include <algorithm>
#include <cmath>

namespace {

using Json = nlohmann::json;

Json Vec2Json(const glm::vec2& v) {
    return Json::array({v.x, v.y});
}

Json Vec4Json(const glm::vec4& v) {
    return Json::array({v.x, v.y, v.z, v.w});
}

glm::vec2 ReadVec2(const Json& data, const char* key, const glm::vec2& fallback) {
    if (!data.contains(key) || !data.at(key).is_array() || data.at(key).size() < 2) {
        return fallback;
    }
    const Json& arr = data.at(key);
    const float x = arr.at(0).get<float>();
    const float y = arr.at(1).get<float>();
    if (!std::isfinite(x) || !std::isfinite(y)) {
        return fallback;
    }
    return {x, y};
}

glm::vec4 ReadVec4(const Json& data, const char* key, const glm::vec4& fallback) {
    if (!data.contains(key) || !data.at(key).is_array() || data.at(key).size() < 4) {
        return fallback;
    }
    const Json& arr = data.at(key);
    glm::vec4 out = fallback;
    for (int i = 0; i < 4; ++i) {
        const float v = arr.at(static_cast<std::size_t>(i)).get<float>();
        if (!std::isfinite(v)) {
            return fallback;
        }
        out[i] = v;
    }
    return out;
}

float ReadFloat(const Json& data, const char* key, float fallback, float minVal, float maxVal) {
    if (!data.contains(key) || !data.at(key).is_number()) {
        return fallback;
    }
    const float v = data.at(key).get<float>();
    if (!std::isfinite(v)) {
        return fallback;
    }
    return std::clamp(v, minVal, maxVal);
}

} // namespace

void EncodeUIComponents(const GameObject& object, Json& data) {
    if (object.uiCanvas) {
        const UICanvasComponent& c = *object.uiCanvas;
        data["uiCanvas"] = {
            {"enabled", c.enabled},
            {"scaleMode", c.scaleMode == UICanvasScaleMode::ConstantPixelSize ? "ConstantPixelSize" : "ScaleWithScreenSize"},
            {"referenceResolution", Vec2Json(c.referenceResolution)},
            {"matchWidthOrHeight", c.matchWidthOrHeight},
            {"sortOrder", c.sortOrder},
            {"blocksGameplayInput", c.blocksGameplayInput}
        };
    }

    if (object.rectTransform) {
        const RectTransformComponent& r = *object.rectTransform;
        data["rectTransform"] = {
            {"anchorMin", Vec2Json(r.anchorMin)},
            {"anchorMax", Vec2Json(r.anchorMax)},
            {"pivot", Vec2Json(r.pivot)},
            {"anchoredPosition", Vec2Json(r.anchoredPosition)},
            {"sizeDelta", Vec2Json(r.sizeDelta)}
        };
    }

    if (object.uiImage) {
        const UIImageComponent& img = *object.uiImage;
        const char* fillStr = "None";
        if (img.fillMethod == UIFillMethod::Horizontal) fillStr = "Horizontal";
        else if (img.fillMethod == UIFillMethod::Vertical) fillStr = "Vertical";
        data["uiImage"] = {
            {"enabled", img.enabled},
            {"texture", img.texture},
            {"color", Vec4Json(img.color)},
            {"cornerRadius", img.cornerRadius},
            {"borderWidth", img.borderWidth},
            {"borderColor", Vec4Json(img.borderColor)},
            {"fillMethod", fillStr},
            {"fillAmount", img.fillAmount},
            {"raycastTarget", img.raycastTarget}
        };
    }

    if (object.uiText) {
        const UITextComponent& t = *object.uiText;
        const char* alignStr = "Center";
        if (t.alignment == UITextAlign::Left) alignStr = "Left";
        else if (t.alignment == UITextAlign::Right) alignStr = "Right";
        data["uiText"] = {
            {"enabled", t.enabled},
            {"text", t.text},
            {"fontAsset", t.fontAsset},
            {"fontSize", t.fontSize},
            {"color", Vec4Json(t.color)},
            {"alignment", alignStr},
            {"wordWrap", t.wordWrap}
        };
    }

    if (object.uiButton) {
        const UIButtonComponent& b = *object.uiButton;
        data["uiButton"] = {
            {"enabled", b.enabled},
            {"interactable", b.interactable},
            {"normalColor", Vec4Json(b.normalColor)},
            {"hoverColor", Vec4Json(b.hoverColor)},
            {"pressedColor", Vec4Json(b.pressedColor)},
            {"disabledColor", Vec4Json(b.disabledColor)},
            {"actionId", b.actionId}
        };
    }

    if (object.uiSlider) {
        const UISliderComponent& s = *object.uiSlider;
        data["uiSlider"] = {
            {"enabled", s.enabled},
            {"interactable", s.interactable},
            {"minValue", s.minValue},
            {"maxValue", s.maxValue},
            {"value", s.value},
            {"wholeNumbers", s.wholeNumbers},
            {"trackColor", Vec4Json(s.trackColor)},
            {"fillColor", Vec4Json(s.fillColor)},
            {"handleColor", Vec4Json(s.handleColor)},
            {"settingKey", s.settingKey}
        };
    }

    if (object.uiToggle) {
        const UIToggleComponent& tog = *object.uiToggle;
        data["uiToggle"] = {
            {"enabled", tog.enabled},
            {"interactable", tog.interactable},
            {"isOn", tog.isOn},
            {"offColor", Vec4Json(tog.offColor)},
            {"onColor", Vec4Json(tog.onColor)},
            {"checkColor", Vec4Json(tog.checkColor)},
            {"settingKey", tog.settingKey}
        };
    }
}

void DecodeUIComponents(const Json& data, GameObject& object) {
    if (data.contains("uiCanvas") && data.at("uiCanvas").is_object()) {
        const Json& d = data.at("uiCanvas");
        UICanvasComponent c;
        c.enabled = d.value("enabled", true);
        const std::string mode = d.value("scaleMode", std::string("ScaleWithScreenSize"));
        c.scaleMode = (mode == "ConstantPixelSize")
            ? UICanvasScaleMode::ConstantPixelSize
            : UICanvasScaleMode::ScaleWithScreenSize;
        c.referenceResolution = glm::max(glm::vec2(320.0f, 200.0f),
                                         ReadVec2(d, "referenceResolution", c.referenceResolution));
        c.matchWidthOrHeight = ReadFloat(d, "matchWidthOrHeight", c.matchWidthOrHeight, 0.0f, 1.0f);
        c.sortOrder = std::clamp(d.value("sortOrder", 0), -1000, 1000);
        c.blocksGameplayInput = d.value("blocksGameplayInput", false);
        object.uiCanvas = c;
    }

    if (data.contains("rectTransform") && data.at("rectTransform").is_object()) {
        const Json& d = data.at("rectTransform");
        RectTransformComponent r;
        r.anchorMin = glm::clamp(ReadVec2(d, "anchorMin", r.anchorMin), glm::vec2(0.0f), glm::vec2(1.0f));
        r.anchorMax = glm::clamp(ReadVec2(d, "anchorMax", r.anchorMax), glm::vec2(0.0f), glm::vec2(1.0f));
        r.pivot = glm::clamp(ReadVec2(d, "pivot", r.pivot), glm::vec2(0.0f), glm::vec2(1.0f));
        r.anchoredPosition = ReadVec2(d, "anchoredPosition", r.anchoredPosition);
        r.sizeDelta = ReadVec2(d, "sizeDelta", r.sizeDelta);
        object.rectTransform = r;
    }

    if (data.contains("uiImage") && data.at("uiImage").is_object()) {
        const Json& d = data.at("uiImage");
        UIImageComponent img;
        img.enabled = d.value("enabled", true);
        img.texture = d.value("texture", std::string{});
        img.color = ReadVec4(d, "color", img.color);
        img.cornerRadius = ReadFloat(d, "cornerRadius", img.cornerRadius, 0.0f, 512.0f);
        img.borderWidth = ReadFloat(d, "borderWidth", img.borderWidth, 0.0f, 64.0f);
        img.borderColor = ReadVec4(d, "borderColor", img.borderColor);
        const std::string fill = d.value("fillMethod", std::string("None"));
        if (fill == "Horizontal") img.fillMethod = UIFillMethod::Horizontal;
        else if (fill == "Vertical") img.fillMethod = UIFillMethod::Vertical;
        else img.fillMethod = UIFillMethod::None;
        img.fillAmount = ReadFloat(d, "fillAmount", img.fillAmount, 0.0f, 1.0f);
        img.raycastTarget = d.value("raycastTarget", true);
        object.uiImage = img;
    }

    if (data.contains("uiText") && data.at("uiText").is_object()) {
        const Json& d = data.at("uiText");
        UITextComponent t;
        t.enabled = d.value("enabled", true);
        t.text = d.value("text", t.text);
        t.fontAsset = d.value("fontAsset", std::string{});
        t.fontSize = ReadFloat(d, "fontSize", t.fontSize, 6.0f, 256.0f);
        t.color = ReadVec4(d, "color", t.color);
        const std::string align = d.value("alignment", std::string("Center"));
        if (align == "Left") t.alignment = UITextAlign::Left;
        else if (align == "Right") t.alignment = UITextAlign::Right;
        else t.alignment = UITextAlign::Center;
        t.wordWrap = d.value("wordWrap", false);
        object.uiText = t;
    }

    if (data.contains("uiButton") && data.at("uiButton").is_object()) {
        const Json& d = data.at("uiButton");
        UIButtonComponent b;
        b.enabled = d.value("enabled", true);
        b.interactable = d.value("interactable", true);
        b.normalColor = ReadVec4(d, "normalColor", b.normalColor);
        b.hoverColor = ReadVec4(d, "hoverColor", b.hoverColor);
        b.pressedColor = ReadVec4(d, "pressedColor", b.pressedColor);
        b.disabledColor = ReadVec4(d, "disabledColor", b.disabledColor);
        b.actionId = d.value("actionId", std::string{});
        object.uiButton = b;
    }

    if (data.contains("uiSlider") && data.at("uiSlider").is_object()) {
        const Json& d = data.at("uiSlider");
        UISliderComponent s;
        s.enabled = d.value("enabled", true);
        s.interactable = d.value("interactable", true);
        s.minValue = ReadFloat(d, "minValue", s.minValue, -100000.0f, 100000.0f);
        s.maxValue = ReadFloat(d, "maxValue", s.maxValue, s.minValue + 0.0001f, 100000.0f);
        s.value = ReadFloat(d, "value", s.value, s.minValue, s.maxValue);
        s.wholeNumbers = d.value("wholeNumbers", false);
        s.trackColor = ReadVec4(d, "trackColor", s.trackColor);
        s.fillColor = ReadVec4(d, "fillColor", s.fillColor);
        s.handleColor = ReadVec4(d, "handleColor", s.handleColor);
        s.settingKey = d.value("settingKey", std::string{});
        object.uiSlider = s;
    }

    if (data.contains("uiToggle") && data.at("uiToggle").is_object()) {
        const Json& d = data.at("uiToggle");
        UIToggleComponent tog;
        tog.enabled = d.value("enabled", true);
        tog.interactable = d.value("interactable", true);
        tog.isOn = d.value("isOn", false);
        tog.offColor = ReadVec4(d, "offColor", tog.offColor);
        tog.onColor = ReadVec4(d, "onColor", tog.onColor);
        tog.checkColor = ReadVec4(d, "checkColor", tog.checkColor);
        tog.settingKey = d.value("settingKey", std::string{});
        object.uiToggle = tog;
    }
}
