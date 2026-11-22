#pragma once
#include "Scene.h"
#include <GL/glew.h>
#include <array>

class LightManager {
public:
    static constexpr int MaximumLights=8;
    void Initialize(GLuint program);
    void Apply(const Scene& scene,const glm::vec3& cameraPosition,const glm::vec3& cameraForward) const;
private:
    GLint ambientColor=-1,ambientIntensity=-1,directionalCount=-1,spotCount=-1,pointCount=-1;
    std::array<GLint,4> directional{};
    std::array<GLint,8> spot{};
    std::array<GLint,4> point{};
};

