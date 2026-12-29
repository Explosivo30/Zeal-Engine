#pragma once

#include "ZealConstants.h"
#include <glm.hpp>
#include <gtc/matrix_transform.hpp>
#include <gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

// Full-frame 35mm cinema/photo sensor height in millimeters
constexpr float kDefaultSensorHeightMm = 24.0f;

// Converts a physical lens focal length (e.g. 24mm, 35mm, 50mm, 85mm) to vertical FOV in degrees
inline float FocalLengthToFovDegrees(float focalLengthMm, float sensorHeightMm = kDefaultSensorHeightMm)
{
    const float safeFocal = std::max(focalLengthMm, 1.0f);
    const float safeSensor = std::max(sensorHeightMm, 1.0f);
    return glm::degrees(2.0f * std::atan(safeSensor / (2.0f * safeFocal)));
}

// Converts vertical FOV in degrees back to physical focal length in millimeters
inline float FovDegreesToFocalLength(float fovDegrees, float sensorHeightMm = kDefaultSensorHeightMm)
{
    const float clampedFov = std::clamp(fovDegrees, 1.0f, 175.0f);
    const float safeSensor = std::max(sensorHeightMm, 1.0f);
    return safeSensor / (2.0f * std::tan(glm::radians(clampedFov) * 0.5f));
}

// Centralized camera snapshot consumed by Renderer (hook for Zeal Director Camera Stack, Viewfinder, TAA & Hi-Z)
struct CameraView
{
    glm::vec3 position{ 0.0f, 0.0f, 0.0f };
    glm::vec3 forward{ 0.0f, 0.0f, -1.0f };
    glm::vec3 up{ 0.0f, 1.0f, 0.0f };

    glm::mat4 view{ 1.0f };
    glm::mat4 projection{ 1.0f };
    glm::mat4 viewProjection{ 1.0f };
    glm::mat4 prevViewProjection{ 1.0f };

    float fovDegrees = ZealConstants::CameraView::DefaultFovDegrees;
    float nearPlane = ZealConstants::CameraView::DefaultNearPlane;
    float farPlane = ZealConstants::CameraView::DefaultFarPlane;
    float sensorHeightMm = kDefaultSensorHeightMm;

    // Cinematic / post-processing hooks (used later by Director's Viewfinder, DoF & TAA)
    float focusDistance = ZealConstants::CameraView::DefaultFocusDistance;
    float aperture = ZealConstants::CameraView::DefaultAperture;
    glm::vec2 jitter{ 0.0f, 0.0f };
    glm::vec2 viewportSize{ 1.0f, 1.0f };

    float FocalLengthMm() const
    {
        return FovDegreesToFocalLength(fovDegrees, sensorHeightMm);
    }

    void SetFocalLengthMm(float focalLengthMm)
    {
        fovDegrees = FocalLengthToFovDegrees(focalLengthMm, sensorHeightMm);
    }

    static CameraView FromPerspective(const glm::vec3& pos,
        const glm::vec3& fwd,
        float fovDeg,
        float aspect,
        float nearP,
        float farP,
        const glm::vec2& viewport = { 1.0f, 1.0f },
        const glm::mat4& prevVP = glm::mat4(1.0f),
        const glm::vec3& upVec = { 0.0f, 1.0f, 0.0f })
    {
        CameraView cam;
        cam.position = pos;
        cam.forward = glm::length(fwd) > 1e-6f ? glm::normalize(fwd) : glm::vec3(0.0f, 0.0f, -1.0f);
        glm::vec3 safeUp = glm::length(upVec) > 1e-6f ? glm::normalize(upVec) : glm::vec3(0.0f, 1.0f, 0.0f);
        if (std::fabs(glm::dot(cam.forward, safeUp)) > 0.9995f)
        {
            safeUp = std::fabs(cam.forward.y) > 0.95f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
        }
        const glm::vec3 right = glm::normalize(glm::cross(cam.forward, safeUp));
        cam.up = glm::normalize(glm::cross(right, cam.forward));
        cam.fovDegrees = fovDeg;
        cam.nearPlane = nearP;
        cam.farPlane = farP;
        cam.viewportSize = glm::max(viewport, glm::vec2(1.0f));

        cam.view = glm::lookAt(cam.position, cam.position + cam.forward, cam.up);
        cam.projection = glm::perspective(glm::radians(fovDeg), std::max(aspect, 0.001f), nearP, farP);
        cam.viewProjection = cam.projection * cam.view;
        cam.prevViewProjection = prevVP;
        return cam;
    }

    static CameraView FromPose(const glm::vec3& pos,
        const glm::quat& orientation,
        float fovDeg,
        float aspect,
        float nearP,
        float farP,
        float focusDist = ZealConstants::CameraView::DefaultFocusDistance,
        float apertureF = ZealConstants::CameraView::DefaultAperture,
        const glm::vec2& viewport = { 1.0f, 1.0f },
        const glm::mat4& prevVP = glm::mat4(1.0f))
    {
        const glm::quat q = glm::length(orientation) > 1e-6f ? glm::normalize(orientation) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        const glm::vec3 fwd = q * glm::vec3(0.0f, 0.0f, -1.0f);
        const glm::vec3 upVec = q * glm::vec3(0.0f, 1.0f, 0.0f);
        CameraView cam = FromPerspective(pos, fwd, fovDeg, aspect, nearP, farP, viewport, prevVP, upVec);
        cam.focusDistance = focusDist;
        cam.aperture = apertureF;
        return cam;
    }
};

// GPU std140 layout uploaded once per frame to UBO binding = 0 (matches ZealCamera.glsl)
struct alignas(16) CameraUniformData
{
    glm::mat4 view{ 1.0f };
    glm::mat4 projection{ 1.0f };
    glm::mat4 viewProjection{ 1.0f };
    glm::mat4 invViewProjection{ 1.0f };
    glm::mat4 prevViewProjection{ 1.0f };
    glm::vec4 positionAndNear{ 0.0f, 0.0f, 0.0f, 0.05f };   // xyz = world pos, w = nearPlane
    glm::vec4 forwardAndFar{ 0.0f, 0.0f, -1.0f, 1000.0f };  // xyz = forward dir, w = farPlane
    glm::vec4 viewportAndJitter{ 1.0f, 1.0f, 0.0f, 0.0f };  // xy = viewport size, zw = TAA jitter
    glm::vec4 lensParams{ 55.0f, 10.0f, 2.8f, 0.0f };       // x = fovDeg, y = focusDist, z = aperture, w = time

    static CameraUniformData FromView(const CameraView& cam, float elapsedSeconds = 0.0f)
    {
        CameraUniformData ubo;
        ubo.view = cam.view;
        ubo.projection = cam.projection;
        ubo.viewProjection = cam.viewProjection;
        ubo.invViewProjection = glm::inverse(cam.viewProjection);
        ubo.prevViewProjection = cam.prevViewProjection;
        ubo.positionAndNear = glm::vec4(cam.position, cam.nearPlane);
        ubo.forwardAndFar = glm::vec4(cam.forward, cam.farPlane);
        ubo.viewportAndJitter = glm::vec4(cam.viewportSize, cam.jitter);
        ubo.lensParams = glm::vec4(cam.fovDegrees, cam.focusDistance, cam.aperture, elapsedSeconds);
        return ubo;
    }
};

static_assert(sizeof(CameraUniformData) == (5 * 64 + 4 * 16), "CameraUniformData must match std140 layout");