#pragma once
#include "EngineExport.h"
#include <vector>
#include <GL/glew.h>
#include <glm.hpp>

struct Vertex {
    glm::vec3 position;
    glm::vec2 uv;
    glm::vec3 normal;

};

struct SkinnedVertex {
    glm::vec3 position;glm::vec2 uv;glm::vec3 normal;
    glm::vec4 joints{0.f},weights{1.f,0.f,0.f,0.f};
};

// One owner for each VAO/VBO. Scene instances refer to the asset by its key.
class Model {
public:
    ENGINE_API explicit Model(const std::vector<Vertex>& vertices);
    ENGINE_API explicit Model(const std::vector<SkinnedVertex>& vertices);
    ENGINE_API Model(const std::vector<float>& positions, const std::vector<float>& uvs, const std::vector<float>& normals);
    ENGINE_API ~Model();
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;
    ENGINE_API Model(Model&& other) noexcept;
    ENGINE_API Model& operator=(Model&& other) noexcept;
    ENGINE_API void Render() const;
    glm::vec3 Min() const { return boundsMin; }
    glm::vec3 Max() const { return boundsMax; }
    unsigned int VertexCount() const { return count; }
private:
    void Release();
    GLuint vao = 0, vbo = 0;
    unsigned int count = 0;
    glm::vec3 boundsMin{0.f}, boundsMax{0.f};
};
