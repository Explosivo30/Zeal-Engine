#include "../EngineRuntimeZeal/GpuCulling.h"

#include <gtc/matrix_transform.hpp>

#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(std::string("GPU Culling test failed: ") + message);
    }
}

void TestStd430Layouts() {
    Require(sizeof(GpuInstanceData) == 192, "GpuInstanceData std430 size");
    Require(offsetof(GpuInstanceData, model) == 0, "GpuInstanceData::model offset");
    Require(offsetof(GpuInstanceData, invModel) == 64, "GpuInstanceData::invModel offset");
    Require(offsetof(GpuInstanceData, boundsSphere) == 128, "GpuInstanceData::boundsSphere offset");
    Require(offsetof(GpuInstanceData, tint) == 144, "GpuInstanceData::tint offset");
    Require(offsetof(GpuInstanceData, meta) == 160, "GpuInstanceData::meta offset");
    Require(offsetof(GpuInstanceData, lodThresholds) == 176, "GpuInstanceData::lodThresholds offset");
    Require(sizeof(DrawElementsIndirectCommand) == 20, "DrawElementsIndirectCommand size");
    Require(sizeof(DrawArraysIndirectCommand) == 16, "DrawArraysIndirectCommand size");
    Require(sizeof(GpuVisibleEntry) == 8, "GpuVisibleEntry size");
    Require(sizeof(GpuCullStats) == 32, "GpuCullStats size");
}

void TestFrustumExtractionAndCulling() {
    const glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat4 proj = glm::perspective(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);
    const FrustumPlanes frustum = ExtractFrustumPlanes(proj * view);

    // Planes must be normalized
    for (const glm::vec4& p : frustum.planes) {
        Require(std::fabs(glm::length(glm::vec3(p)) - 1.0f) < 1e-4f, "frustum plane normalized");
    }

    // Center inside frustum
    Require(SphereInFrustum(frustum, glm::vec3(0.0f, 0.0f, -10.0f), 1.0f), "center sphere visible");

    // Outside each of the six planes
    Require(!SphereInFrustum(frustum, glm::vec3(0.0f, 0.0f, 5.0f), 1.0f), "behind camera culled");
    Require(!SphereInFrustum(frustum, glm::vec3(0.0f, 0.0f, -110.0f), 1.0f), "beyond far plane culled");
    Require(!SphereInFrustum(frustum, glm::vec3(-40.0f, 0.0f, -10.0f), 1.0f), "far left culled");
    Require(!SphereInFrustum(frustum, glm::vec3(40.0f, 0.0f, -10.0f), 1.0f), "far right culled");
    Require(!SphereInFrustum(frustum, glm::vec3(0.0f, 30.0f, -10.0f), 1.0f), "far top culled");
    Require(!SphereInFrustum(frustum, glm::vec3(0.0f, -30.0f, -10.0f), 1.0f), "far bottom culled");

    // Sphere intersecting the far plane must remain conservatively visible
    Require(SphereInFrustum(frustum, glm::vec3(0.0f, 0.0f, -101.0f), 2.5f), "plane-straddling sphere kept visible");
}

void TestHiZPyramidAndProjection() {
    Require(ComputeHiZMipCount(1440, 900) == 11, "1440x900 Hi-Z mip count");
    Require(ComputeHiZMipCount(1, 1) == 1, "1x1 Hi-Z mip count");
    const glm::ivec2 oddMip = ComputeHiZMipSize(1287, 713, 1);
    Require(oddMip.x == 643 && oddMip.y == 356, "odd Hi-Z mip size");
    const glm::ivec2 topMip = ComputeHiZMipSize(1440, 900, 10);
    Require(topMip.x == 1 && topMip.y == 1, "top Hi-Z mip reaches 1x1");

    const glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat4 proj = glm::perspective(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);

    const ProjectedSphereBounds nearBox = ProjectSphereForHiZ(glm::vec3(0.0f, 0.0f, -5.0f), 1.0f, view, proj, 0.1f);
    const ProjectedSphereBounds farBox = ProjectSphereForHiZ(glm::vec3(0.0f, 0.0f, -20.0f), 1.0f, view, proj, 0.1f);
    Require(nearBox.validForHiZ && farBox.validForHiZ, "in-view spheres valid for Hi-Z");
    Require(nearBox.nearestDepth < farBox.nearestDepth, "farther sphere has larger nearest NDC depth");
    Require(nearBox.minUv.x < 0.5f && nearBox.maxUv.x > 0.5f && nearBox.minUv.y < 0.5f && nearBox.maxUv.y > 0.5f,
        "centered sphere brackets UV center");

    const int mipNear = ComputeHiZSampleMip(nearBox.minUv, nearBox.maxUv, 1440, 900, 10);
    const int mipFar = ComputeHiZSampleMip(farBox.minUv, farBox.maxUv, 1440, 900, 10);
    Require(mipNear > mipFar && mipFar >= 0 && mipNear <= 10, "larger screen footprint picks higher Hi-Z mip");

    // Near-plane-intersecting and off-screen spheres must never be falsely Hi-Z occluded
    const ProjectedSphereBounds touchingNear = ProjectSphereForHiZ(glm::vec3(0.0f, 0.0f, -0.5f), 1.0f, view, proj, 0.1f);
    Require(!touchingNear.validForHiZ, "near-plane intersecting sphere bypasses Hi-Z");

    const ProjectedSphereBounds offScreen = ProjectSphereForHiZ(glm::vec3(100.0f, 0.0f, -10.0f), 1.0f, view, proj, 0.1f);
    Require(!offScreen.validForHiZ, "off-screen sphere bypasses Hi-Z");

    // Peripheral sphere straddling the viewport edge must never be Hi-Z culled against border pixels
    const ProjectedSphereBounds edgeStraddling = ProjectSphereForHiZ(glm::vec3(-10.0f, 0.0f, -10.0f), 1.5f, view, proj, 0.1f);
    Require(!edgeStraddling.validForHiZ, "viewport-edge peripheral sphere bypasses Hi-Z");
}

} // namespace

void RunGpuCullingTests() {
    TestStd430Layouts();
    TestFrustumExtractionAndCulling();
    TestHiZPyramidAndProjection();
}
