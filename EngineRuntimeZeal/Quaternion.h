#pragma once
#include "Vector3.h"
#include <gtc/quaternion.hpp>

// Identity by default. Euler angles follow Transform::Matrix (Z * Y * X).
struct Quaternion {
    float x = 0.f, y = 0.f, z = 0.f, w = 1.f;

    Quaternion() = default;
    Quaternion(float x, float y, float z, float w) : x(x), y(y), z(z), w(w) {}
    explicit Quaternion(const glm::quat& q) : Quaternion(q.x, q.y, q.z, q.w) {}
    glm::quat ToGLM() const { return glm::quat(w, x, y, z); }

    float Magnitude() const { return glm::length(ToGLM()); }
    Quaternion Normalized() const {
        const float length = Magnitude();
        if (length <= 0.00001f) return {};
        return Quaternion(ToGLM() / length);
    }

    static Quaternion AngleAxis(float degrees, const Vector3& axis) {
        const Vector3 direction = axis.Normalized();
        if (direction == Vector3{}) return {};
        return Quaternion(glm::angleAxis(glm::radians(degrees), glm::vec3(direction)));
    }
    static Quaternion Euler(float xDegrees, float yDegrees, float zDegrees) {
        // Match Transform::Matrix() and ToEuler() rotation order: Rz * Ry * Rx (intrinsic ZYX).
        const glm::quat qz = glm::angleAxis(glm::radians(zDegrees), glm::vec3(0.f, 0.f, 1.f));
        const glm::quat qy = glm::angleAxis(glm::radians(yDegrees), glm::vec3(0.f, 1.f, 0.f));
        const glm::quat qx = glm::angleAxis(glm::radians(xDegrees), glm::vec3(1.f, 0.f, 0.f));
        return Quaternion(qz * qy * qx).Normalized();
    }
    static Quaternion Euler(const Vector3& degrees) { return Euler(degrees.x, degrees.y, degrees.z); }
    Vector3 ToEuler() const {
        const glm::mat3 m = glm::mat3_cast(Normalized().ToGLM());
        const float horizontal = std::hypot(m[0][0], m[0][1]);
        const float pitch = std::atan2(-m[0][2], horizontal);
        if (horizontal < 0.00001f)
            return glm::degrees(glm::vec3(std::atan2(-m[2][1], m[1][1]), pitch, 0.f));
        return glm::degrees(glm::vec3(std::atan2(m[1][2], m[2][2]), pitch, std::atan2(m[0][1], m[0][0])));
    }

    static float Dot(const Quaternion& a, const Quaternion& b) { return glm::dot(a.ToGLM(), b.ToGLM()); }
    static float Angle(const Quaternion& a, const Quaternion& b) {
        const glm::quat delta = glm::conjugate(a.Normalized().ToGLM()) * b.Normalized().ToGLM();
        return glm::degrees(2.f * std::atan2(glm::length(glm::vec3(delta.x, delta.y, delta.z)), std::abs(delta.w)));
    }
    float ToAngle() const { return Angle(Quaternion{}, *this); }
    Quaternion Inverse() const { return Quaternion(glm::conjugate(Normalized().ToGLM())); }
    Quaternion operator*(const Quaternion& other) const { return Quaternion(ToGLM() * other.ToGLM()); }
    Vector3 Rotate(const Vector3& vector) const { return Normalized().ToGLM() * glm::vec3(vector); }
    Vector3 InverseRotate(const Vector3& vector) const { return Inverse().Rotate(vector); }

    static Quaternion Slerp(const Quaternion& a, const Quaternion& b, float t) {
        return Quaternion(glm::slerp(a.Normalized().ToGLM(), b.Normalized().ToGLM(), glm::clamp(t, 0.f, 1.f))).Normalized();
    }
};
