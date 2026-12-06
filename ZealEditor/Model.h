#pragma once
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
    explicit Model(const std::vector<Vertex>& vertices);
    explicit Model(const std::vector<SkinnedVertex>& vertices);
    Model(const std::vector<float>& positions, const std::vector<float>& uvs, const std::vector<float>& normals);
    ~Model();
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;
    Model(Model&& other) noexcept;
    Model& operator=(Model&& other) noexcept;
    void Render() const;
    glm::vec3 Min() const { return boundsMin; }
    glm::vec3 Max() const { return boundsMax; }
    unsigned int VertexCount() const { return count; }
private:
    void Release();
    GLuint vao = 0, vbo = 0;
    unsigned int count = 0;
    glm::vec3 boundsMin{0.f}, boundsMax{0.f};
};
