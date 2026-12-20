#version 460 core

in vec2 vUV;
in vec4 vColor;
in vec4 vLocalRect;
in vec4 vParams;
in vec4 vBorderColor;

uniform sampler2D uTexture;

out vec4 FragColor;

float SdRoundedBox(vec2 p, vec2 halfSize, float radius) {
    vec2 q = abs(p) - halfSize + vec2(radius);
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius;
}

void main() {
    float mode = vParams.z;

    // Mode 2 renders single-channel antialiased glyph masks from UIFont atlas
    if (mode > 1.5) {
        float coverage = texture(uTexture, vUV).r;
        float alpha = vColor.a * coverage;
        if (alpha <= 0.002) {
            discard;
        }
        FragColor = vec4(vColor.rgb, alpha);
        return;
    }

    vec4 baseColor = vColor;
    if (mode > 0.5) {
        baseColor *= texture(uTexture, vUV);
    }

    vec2 rectSize = max(vLocalRect.zw, vec2(1.0));
    float radius = clamp(vParams.x, 0.0, min(rectSize.x, rectSize.y) * 0.5);
    float borderW = max(0.0, vParams.y);

    if (radius > 0.01 || borderW > 0.01) {
        vec2 halfSize = rectSize * 0.5;
        vec2 localPos = vLocalRect.xy - halfSize;
        float dist = SdRoundedBox(localPos, halfSize, radius);
        float edgeAlpha = 1.0 - smoothstep(-0.75, 0.75, dist);
        if (edgeAlpha <= 0.002) {
            discard;
        }

        if (borderW > 0.01 && vBorderColor.a > 0.002) {
            float borderMask = smoothstep(-borderW - 0.75, -borderW + 0.75, dist);
            baseColor = mix(baseColor, vBorderColor, borderMask * vBorderColor.a);
        }
        baseColor.a *= edgeAlpha;
    }

    if (baseColor.a <= 0.002) {
        discard;
    }
    FragColor = baseColor;
}
