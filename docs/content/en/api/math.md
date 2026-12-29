# Vector2, Vector3, Quaternion & Polar

**Headers:** `#include "Vector2.h"`, `#include "Vector3.h"`, `#include "Quaternion.h"`, `#include "Polar.h"` (all included by `Component.h`) · **Module:** `EngineRuntimeZeal`

Value-type math structs tailored for gameplay scripting, with implicit/explicit GLM interoperability (`glm::vec2`, `glm::vec3`, `glm::quat`). All angles exposed to scripts are in **degrees**.

## `Vector2`

Fields: `float x = 0.f, y = 0.f;` (implicitly converts to/from `glm::vec2`).

| Member | Description |
| --- | --- |
| `+`, `-`, `+=`, `-=`, `* scalar`, `/ scalar`, `* Vector2`, `==`, `!=` | Standard component-wise arithmetic and comparisons. |
| `float Magnitude() const` | Euclidean length. |
| `Vector2 Normalized() const` | Unit vector (returns `{0, 0}` if length <= `1e-5`). |
| `static float Distance(a, b)` | Euclidean distance between two points. |
| `static Vector2 Lerp(a, b, float t)` | Clamped linear interpolation (`t` in `[0, 1]`). |
| `static float Dot(a, b)` / `static float Cross(a, b)` | 2D dot product and scalar cross product (`a.x*b.y - a.y*b.x`). |
| `static float Angle(a, b)` | Unsigned angle in degrees between two vectors. |
| `Zero()`, `One()`, `Right()`, `Left()`, `Up()`, `Down()` | Static unit direction constants. |

## `Vector3`

Fields: `float x = 0.f, y = 0.f, z = 0.f;` (implicitly converts to/from `glm::vec3`).

| Member | Description |
| --- | --- |
| `+`, `-`, `+=`, `-=`, `* scalar`, `/ scalar`, `* Vector3`, `==`, `!=` | Component-wise arithmetic and comparisons. |
| `float Magnitude() const` / `Vector3 Normalized() const` | Length and safe normalization. |
| `static float Distance(a, b)` / `static Vector3 Lerp(a, b, float t)` | Distance and clamped linear interpolation. |
| `static float Dot(a, b)` / `static Vector3 Cross(a, b)` | 3D dot and cross products. |
| `static float Angle(a, b)` | Unsigned angle in degrees between `a` and `b`. |
| `Zero()`, `One()`, `Right()`, `Left()`, `Up()`, `Down()`, `Forward()`, `Back()` | Static basis constants (`Forward = {0,0,1}`, `Up = {0,1,0}`, `Right = {1,0,0}`). |

## `Quaternion`

Fields: `float x = 0.f, y = 0.f, z = 0.f, w = 1.f;` (identity by default; matches `Transform::Matrix` intrinsic `Z * Y * X` Euler order).

| Member | Description |
| --- | --- |
| `glm::quat ToGLM() const` | Converts to `glm::quat(w, x, y, z)`. |
| `float Magnitude() const` / `Quaternion Normalized() const` | Length and unit normalization. |
| `static Quaternion AngleAxis(float degrees, const Vector3& axis)` | Builds a rotation around `axis` by `degrees`. |
| `static Quaternion Euler(float xDeg, float yDeg, float zDeg)` / `Euler(const Vector3&)` | Builds a quaternion matching `Rz * Ry * Rx`. |
| `Vector3 ToEuler() const` | Converts back to Euler degrees `(x, y, z)`. |
| `static float Dot(a, b)` / `static float Angle(a, b)` / `float ToAngle() const` | Dot product and angular difference in degrees. |
| `Quaternion Inverse() const` | Unit conjugate inverse. |
| `Quaternion operator*(const Quaternion& other) const` | Composes two rotations. |
| `Vector3 Rotate(const Vector3& v) const` / `InverseRotate(const Vector3& v) const` | Rotates a vector forward or inversely. |
| `static Quaternion Slerp(a, b, float t)` | Clamped spherical linear interpolation. |

## `Polar2` & `Spherical3`

Coordinate helpers in `Polar.h`:

- **`Polar2`**: `{ float radius, azimuthDegrees }` — `ToCartesian()`, `FromCartesian(Vector2)`, `Magnitude()`, `Normalized()`, `Dot`, `Cross`, `Angle`, `Lerp`, `+`, `-`, `*`.
- **`Spherical3`**: `{ float radius, azimuthDegrees, inclinationDegrees }` — `ToCartesian()`, `FromCartesian(Vector3)`, `Magnitude()`, `Normalized()`, `Dot`, `Cross`, `Angle`, `Lerp`, `+`, `-`, `*`.
