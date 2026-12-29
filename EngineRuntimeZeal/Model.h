#pragma once
#include "Animation.h"
#include "RHI.h"
#include "EngineExport.h"
#include <cstdint>
#include <vector>
#include <GL/glew.h>
#include <glm.hpp>

struct Vertex {
    glm::vec3 position;
    glm::vec2 uv;
    glm::vec3 normal;
};

// One owner for each VAO/VBO/EBO. Scene instances refer to the asset by its key.
class Model {
public:
    ENGINE_API explicit Model(const std::vector<Vertex>& vertices);
    ENGINE_API explicit Model(const std::vector<SkinnedVertex>& vertices,
                              const std::vector<std::uint32_t>& indices = {},
                              const std::vector<SkinnedSubMesh>& submeshes = {});
    ENGINE_API Model(const std::vector<float>& positions, const std::vector<float>& uvs, const std::vector<float>& normals);
    ENGINE_API ~Model();
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;
    ENGINE_API Model(Model&& other) noexcept;
    ENGINE_API Model& operator=(Model&& other) noexcept;
    ENGINE_API void Render() const;
    ENGINE_API void RenderSubMesh(std::size_t subMeshIndex) const;
    const std::vector<SkinnedSubMesh>& SubMeshes() const { return submeshes; }
    Zeal::RHI::GpuBuffer shapeDeltas;
    ENGINE_API void DrawPrimitive(const SkinPrimitive& part) const;
    glm::vec3 Min() const { return boundsMin; }
    glm::vec3 Max() const { return boundsMax; }
    unsigned int VertexCount() const { return count; }
private:
    void Release();
    GLuint vao = 0, vbo = 0, ebo = 0;
    unsigned int count = 0;
    bool indexed = false;
    glm::vec3 boundsMin{0.f}, boundsMax{0.f};
    std::vector<SkinnedSubMesh> submeshes;
};
