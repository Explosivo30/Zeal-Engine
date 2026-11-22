#pragma once
#include "../Dependencies/GLM/include/glm.hpp"

struct Vector3 {
    float x = 0.f;
    float y = 0.f;
    float z = 0.f;

    Vector3() = default;
    Vector3(float xValue, float yValue, float zValue) : x(xValue), y(yValue), z(zValue) {}
    Vector3(const glm::vec3& value) : Vector3(value.x, value.y, value.z) {}
    operator glm::vec3() const { return {x, y, z}; }

    bool operator==(const Vector3& other) const { return x == other.x && y == other.y && z == other.z; }
    bool operator!=(const Vector3& other) const { return !(*this == other); }
    Vector3& operator+=(const Vector3& other) { x += other.x; y += other.y; z += other.z; return *this; }
    Vector3& operator-=(const Vector3& other) { x -= other.x; y -= other.y; z -= other.z; return *this; }
    Vector3 operator+(const Vector3& other) const { return {x + other.x, y + other.y, z + other.z}; }
    Vector3 operator-(const Vector3& other) const { return {x - other.x, y - other.y, z - other.z}; }
    Vector3 operator*(float scalar) const { return {x * scalar, y * scalar, z * scalar}; }
    friend Vector3 operator*(float scalar, const Vector3& value) { return value * scalar; }
    Vector3 operator/(float scalar) const { return {x / scalar, y / scalar, z / scalar}; }

    static float Distance(const Vector3& a, const Vector3& b) {
        return glm::distance(glm::vec3(a), glm::vec3(b));
    }
    static Vector3 Lerp(const Vector3& a, const Vector3& b, float t) {
        return glm::mix(glm::vec3(a), glm::vec3(b), glm::clamp(t, 0.f, 1.f));
    }
    Vector3 Normalized() const {
        const float length = glm::length(glm::vec3(*this));
        if (length <= 0.00001f) return {};
        return glm::vec3(*this) / length;
    }
};
