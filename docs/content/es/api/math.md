# Vector2, Vector3, Quaternion y Polar

**Headers:** `#include "Vector2.h"`, `#include "Vector3.h"`, `#include "Quaternion.h"`, `#include "Polar.h"` (todos incluidos por `Component.h`) · **Módulo:** `EngineRuntimeZeal`

Tipos matemáticos por valor pensados para scripts de gameplay, con interoperabilidad directa con GLM (`glm::vec2`, `glm::vec3`, `glm::quat`). Todos los ángulos expuestos a scripts se expresan en **grados**.

## `Vector2`

Campos: `float x = 0.f, y = 0.f;` (conversión implícita desde/hacia `glm::vec2`).

| Miembro | Descripción |
| --- | --- |
| `+`, `-`, `+=`, `-=`, `* scalar`, `/ scalar`, `* Vector2`, `==`, `!=` | Aritmética componente a componente y comparaciones. |
| `float Magnitude() const` | Longitud euclídea. |
| `Vector2 Normalized() const` | Vector unitario (devuelve `{0, 0}` si longitud <= `1e-5`). |
| `static float Distance(a, b)` | Distancia euclídea entre dos puntos. |
| `static Vector2 Lerp(a, b, float t)` | Interpolación lineal acotada (`t` en `[0, 1]`). |
| `static float Dot(a, b)` / `static float Cross(a, b)` | Producto escalar y producto cruz 2D (`a.x*b.y - a.y*b.x`). |
| `static float Angle(a, b)` | Ángulo sin signo en grados entre dos vectores. |
| `Zero()`, `One()`, `Right()`, `Left()`, `Up()`, `Down()` | Constantes estáticas de dirección. |

## `Vector3`

Campos: `float x = 0.f, y = 0.f, z = 0.f;` (conversión implícita desde/hacia `glm::vec3`).

| Miembro | Descripción |
| --- | --- |
| `+`, `-`, `+=`, `-=`, `* scalar`, `/ scalar`, `* Vector3`, `==`, `!=` | Aritmética componente a componente y comparaciones. |
| `float Magnitude() const` / `Vector3 Normalized() const` | Longitud y normalización segura. |
| `static float Distance(a, b)` / `static Vector3 Lerp(a, b, float t)` | Distancia e interpolación lineal acotada. |
| `static float Dot(a, b)` / `static Vector3 Cross(a, b)` | Productos escalar y vectorial 3D. |
| `static float Angle(a, b)` | Ángulo sin signo en grados entre `a` y `b`. |
| `Zero()`, `One()`, `Right()`, `Left()`, `Up()`, `Down()`, `Forward()`, `Back()` | Base estándar (`Forward = {0,0,1}`, `Up = {0,1,0}`, `Right = {1,0,0}`). |

## `Quaternion`

Campos: `float x = 0.f, y = 0.f, z = 0.f, w = 1.f;` (identidad por defecto; coincide con el orden Euler intrínseco `Z * Y * X` de `Transform::Matrix`).

| Miembro | Descripción |
| --- | --- |
| `glm::quat ToGLM() const` | Convierte a `glm::quat(w, x, y, z)`. |
| `float Magnitude() const` / `Quaternion Normalized() const` | Norma y normalización unitaria. |
| `static Quaternion AngleAxis(float degrees, const Vector3& axis)` | Construye una rotación de `degrees` grados alrededor de `axis`. |
| `static Quaternion Euler(float xDeg, float yDeg, float zDeg)` / `Euler(const Vector3&)` | Construye un cuaternión equivalente a `Rz * Ry * Rx`. |
| `Vector3 ToEuler() const` | Convierte de vuelta a grados Euler `(x, y, z)`. |
| `static float Dot(a, b)` / `static float Angle(a, b)` / `float ToAngle() const` | Producto escalar y diferencia angular en grados. |
| `Quaternion Inverse() const` | Inverso conjugado unitario. |
| `Quaternion operator*(const Quaternion& other) const` | Compone dos rotaciones. |
| `Vector3 Rotate(const Vector3& v) const` / `InverseRotate(const Vector3& v) const` | Rota un vector hacia delante o en sentido inverso. |
| `static Quaternion Slerp(a, b, float t)` | Interpolación esférica lineal acotada. |

## `Polar2` y `Spherical3`

Utilidades de coordenadas en `Polar.h`:

- **`Polar2`**: `{ float radius, azimuthDegrees }` — `ToCartesian()`, `FromCartesian(Vector2)`, `Magnitude()`, `Normalized()`, `Dot`, `Cross`, `Angle`, `Lerp`, `+`, `-`, `*`.
- **`Spherical3`**: `{ float radius, azimuthDegrees, inclinationDegrees }` — `ToCartesian()`, `FromCartesian(Vector3)`, `Magnitude()`, `Normalized()`, `Dot`, `Cross`, `Angle`, `Lerp`, `+`, `-`, `*`.
