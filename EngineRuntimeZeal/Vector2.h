#pragma once
#include <cmath>
#include "../Dependencies/GLM/include/glm.hpp"

struct Vector2 {
    float x = 0.f;
    float y = 0.f;


    Vector2() = default;
    Vector2(float xValue, float yValue) : x(xValue), y(yValue) {}
    Vector2(const glm::vec2& value) : Vector2(value.x, value.y) {}
    operator glm::vec2() const { return {x, y}; }

    bool operator==(const Vector2& other) const { return x == other.x && y == other.y; }
    bool operator!=(const Vector2& other) const { return !(*this == other); }
    Vector2& operator+=(const Vector2& other) { x += other.x; y += other.y; return *this; }
    Vector2& operator-=(const Vector2& other) { x -= other.x; y -= other.y; return *this; }
    Vector2 operator+(const Vector2& other) const { return {x + other.x, y + other.y}; }
    Vector2 operator-(const Vector2& other) const { return {x - other.x, y - other.y}; }
    Vector2 operator*(float scalar) const { return {x * scalar, y * scalar}; }
    friend Vector2 operator*(float scalar, const Vector2& value) { return value * scalar; }
    Vector2 operator/(float scalar) const { return {x / scalar, y / scalar}; }

    static float Distance(const Vector2& a, const Vector2& b) {
        return glm::distance(glm::vec2(a), glm::vec2(b));
    }
    static Vector2 Lerp(const Vector2& a, const Vector2& b, float t) {
        return glm::mix(glm::vec2(a), glm::vec2(b), glm::clamp(t, 0.f, 1.f));
    }
    float Magnitude() const { return glm::length(glm::vec2(*this)); }

    static float Dot(const Vector2& a, const Vector2& b) {
        return glm::dot(glm::vec2(a), glm::vec2(b));
    }

    static float Cross(const Vector2& a, const Vector2& b) {
        return a.x * b.y - a.y * b.x;
    }

    // Angles exposed to gameplay scripts are in degrees.
    static float Angle(const Vector2& a, const Vector2& b) {
        const Vector2 first = a.Normalized();
        const Vector2 second = b.Normalized();
        if (first == Vector2{} || second == Vector2{}) return 0.f;
        return glm::degrees(std::atan2(std::abs(Cross(first, second)), Dot(first, second)));
    }

    Vector2 operator*(const Vector2& other) const { return glm::vec2(*this) * glm::vec2(other); }
    static Vector2 Zero() { return {0, 0}; }
    static Vector2 One() { return {1, 1}; }
    static Vector2 Right() { return {1, 0}; }
    static Vector2 Left() { return {-1, 0}; }
    static Vector2 Up() { return {0, 1}; }
    static Vector2 Down() { return {0, -1}; }

    Vector2 Normalized() const {
        const float length = Magnitude();
        if (length <= 0.00001f) return {};
        return glm::vec2(*this) / length;
    }
};
