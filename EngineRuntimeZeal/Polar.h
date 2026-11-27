#pragma once
#include "Vector2.h"
#include "Vector3.h"

// Azimuth turns from +X toward +Y.
struct Polar2 {
    float radius = 0.f;
    float azimuthDegrees = 0.f;

    Vector2 ToCartesian() const {
        const float azimuth = glm::radians(azimuthDegrees);
        return {radius * std::cos(azimuth), radius * std::sin(azimuth)};
    }

    static Polar2 FromCartesian(const Vector2& point) {
        const float radius = point.Magnitude();
        if (radius == 0.f) return {};
        return {radius, glm::degrees(std::atan2(point.y, point.x))};
    }

    float Magnitude() const { return std::abs(radius); }
    Polar2 Normalized() const { return FromCartesian(ToCartesian().Normalized()); }
    Polar2 operator+(const Polar2& other) const { return FromCartesian(ToCartesian() + other.ToCartesian()); }
    Polar2 operator-(const Polar2& other) const { return FromCartesian(ToCartesian() - other.ToCartesian()); }
    Polar2 operator*(float scalar) const { return FromCartesian(ToCartesian() * scalar); }

    static float Dot(const Polar2& a, const Polar2& b) {
        return Vector2::Dot(a.ToCartesian(), b.ToCartesian());
    }
    static float Cross(const Polar2& a, const Polar2& b) {
        return Vector2::Cross(a.ToCartesian(), b.ToCartesian());
    }
    static float Angle(const Polar2& a, const Polar2& b) {
        return Vector2::Angle(a.ToCartesian(), b.ToCartesian());
    }
    static Polar2 Lerp(const Polar2& a, const Polar2& b, float t) {
        return FromCartesian(Vector2::Lerp(a.ToCartesian(), b.ToCartesian(), t));
    }
};

// Azimuth turns from +X toward +Y; inclination is measured from +Z.
struct Spherical3 {
    float radius = 0.f;
    float azimuthDegrees = 0.f;
    float inclinationDegrees = 0.f;

    Vector3 ToCartesian() const {
        const float azimuth = glm::radians(azimuthDegrees);
        const float inclination = glm::radians(inclinationDegrees);
        const float horizontal = radius * std::sin(inclination);
        return {horizontal * std::cos(azimuth), horizontal * std::sin(azimuth), radius * std::cos(inclination)};
    }

    static Spherical3 FromCartesian(const Vector3& point) {
        const float radius = point.Magnitude();
        if (radius == 0.f) return {};
        return {radius, glm::degrees(std::atan2(point.y, point.x)),
                glm::degrees(std::atan2(std::hypot(point.x, point.y), point.z))};
    }

    float Magnitude() const { return std::abs(radius); }
    Spherical3 Normalized() const { return FromCartesian(ToCartesian().Normalized()); }
    Spherical3 operator+(const Spherical3& other) const { return FromCartesian(ToCartesian() + other.ToCartesian()); }
    Spherical3 operator-(const Spherical3& other) const { return FromCartesian(ToCartesian() - other.ToCartesian()); }
    Spherical3 operator*(float scalar) const { return FromCartesian(ToCartesian() * scalar); }

    static float Dot(const Spherical3& a, const Spherical3& b) {
        return Vector3::Dot(a.ToCartesian(), b.ToCartesian());
    }
    static Spherical3 Cross(const Spherical3& a, const Spherical3& b) {
        return FromCartesian(Vector3::Cross(a.ToCartesian(), b.ToCartesian()));
    }
    static float Angle(const Spherical3& a, const Spherical3& b) {
        return Vector3::Angle(a.ToCartesian(), b.ToCartesian());
    }
    static Spherical3 Lerp(const Spherical3& a, const Spherical3& b, float t) {
        return FromCartesian(Vector3::Lerp(a.ToCartesian(), b.ToCartesian(), t));
    }
};

