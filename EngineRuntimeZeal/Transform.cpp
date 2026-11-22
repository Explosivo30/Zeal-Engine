#include "Transform.h"
#include <gtc/matrix_transform.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <gtx/euler_angles.hpp>

#include <algorithm>
#include <cmath>

glm::mat4 Transform::Matrix() const {
    auto m = glm::translate(glm::mat4(1.f), position);
    m = glm::rotate(m, glm::radians(rotation.z), glm::vec3(0, 0, 1));
    m = glm::rotate(m, glm::radians(rotation.y), glm::vec3(0, 1, 0));
    m = glm::rotate(m, glm::radians(rotation.x), glm::vec3(1, 0, 0));
    return glm::scale(m, scale);
}

std::optional<Transform> Transform::FromMatrix(const glm::mat4& m) {
    Transform result; result.position = glm::vec3(m[3]);
    glm::mat3 r(m);
    for (int i = 0; i < 3; ++i) {
        result.scale[i] = glm::length(r[i]);
        if (!std::isfinite(result.scale[i]) || result.scale[i] < MinimumScale || result.scale[i]>10000.f)return {};
        r[i] /= result.scale[i];
    }
    if (std::abs(glm::dot(r[0], r[1])) > .0001f || std::abs(glm::dot(r[0], r[2])) > .0001f ||
        std::abs(glm::dot(r[1], r[2])) > .0001f || glm::determinant(r) <= 0)return {};
    const float y = std::asin(std::clamp(-r[0][2], -1.f, 1.f));
    float x, z;
    if (std::abs(std::cos(y)) > .0001f) { x = std::atan2(r[1][2], r[2][2]); z = std::atan2(r[0][1], r[0][0]); }
    else { x = std::atan2(-r[2][1], r[1][1]); z = 0; }
    result.rotation = glm::degrees(glm::vec3(x, y, z));
    for (int i = 0; i < 3; ++i)if (!std::isfinite(result.position[i]))return {};
    return result;
}

void Transform::Rotate(float xDegrees, float yDegrees, float zDegrees)
{
    const glm::mat4 current = glm::eulerAngleZYX(
        glm::radians(rotation.z),
        glm::radians(rotation.y),
        glm::radians(rotation.x)
    );

    const glm::mat4 delta = glm::eulerAngleZYX(
        glm::radians(zDegrees),
        glm::radians(yDegrees),
        glm::radians(xDegrees)
    );

    const glm::mat4 result = current * delta;

    glm::vec3 angles;
    glm::extractEulerAngleZYX(result, angles.z, angles.y, angles.x);
    rotation = glm::degrees(angles);
}
