#pragma once
#include <cmath>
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
    float Magnitude() const { return glm::length(glm::vec3(*this)); }

    static float Dot(const Vector3& a, const Vector3& b) {
        return glm::dot(glm::vec3(a), glm::vec3(b));
    }

    static Vector3 Cross(const Vector3& a, const Vector3& b) {
        return glm::cross(glm::vec3(a), glm::vec3(b));
    }

    // Angles exposed to gameplay scripts are in degrees.
    static float Angle(const Vector3& a, const Vector3& b) {
        const Vector3 first = a.Normalized();
        const Vector3 second = b.Normalized();
        if (first == Vector3{} || second == Vector3{}) return 0.f;
        return glm::degrees(std::atan2(Cross(first, second).Magnitude(), Dot(first, second)));
    }

    Vector3 operator*(const Vector3& other) const { return glm::vec3(*this) * glm::vec3(other); }
    static Vector3 Zero() { return {0, 0, 0}; }
    static Vector3 One() { return {1, 1, 1}; }
    static Vector3 Right() { return {1, 0, 0}; }
    static Vector3 Left() { return {-1, 0, 0}; }
    static Vector3 Up() { return {0, 1, 0}; }
    static Vector3 Down() { return {0, -1, 0}; }
    static Vector3 Forward() { return {0, 0, 1}; }
    static Vector3 Back() { return {0, 0, -1}; }

    Vector3 Normalized() const {
        const float length = Magnitude();
        if (length <= 0.00001f) return {};
        return glm::vec3(*this) / length;
    }
};
