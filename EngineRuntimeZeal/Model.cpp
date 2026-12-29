#include "Model.h"
#include <algorithm>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {
std::vector<Vertex> Convert(const std::vector<float>& p,
                            const std::vector<float>& uv,
                            const std::vector<float>& n) {
    if (p.size() % 3 || uv.size() != p.size() / 3 * 2 || n.size() != p.size())
        throw std::runtime_error("Incompatible model attributes.");
    std::vector<Vertex> result;
    for (size_t i = 0; i < p.size() / 3; ++i)
        result.push_back({{p[i * 3], p[i * 3 + 1], p[i * 3 + 2]}, {uv[i * 2], uv[i * 2 + 1]}, {n[i * 3], n[i * 3 + 1], n[i * 3 + 2]}});
    return result;
}
} // namespace

Model::Model(const std::vector<float>& p, const std::vector<float>& uv, const std::vector<float>& n)
    : Model(Convert(p, uv, n)) {}

Model::Model(const std::vector<Vertex>& vertices) {
    if (vertices.empty() || vertices.size() % 3 || vertices.size() > std::numeric_limits<GLsizei>::max())
        throw std::runtime_error("Empty or invalid geometry.");
    count = static_cast<unsigned int>(vertices.size());
    indexed = false;
    boundsMin = boundsMax = vertices.front().position;
    for (const auto& v : vertices) {
        boundsMin = glm::min(boundsMin, v.position);
        boundsMax = glm::max(boundsMax, v.position);
    }
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(Vertex), vertices.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, position)));
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, uv)));
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, normal)));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

// Single-upload GPU skinned mesh constructor using true integer uvec4 joints (glVertexAttribIPointer) + tangents + optional EBO/submeshes.
Model::Model(const std::vector<SkinnedVertex>& vertices,
             const std::vector<std::uint32_t>& indices,
             const std::vector<SkinnedSubMesh>& inSubmeshes) {
    if (vertices.empty() || vertices.size() > std::numeric_limits<GLsizei>::max())
        throw std::runtime_error("Empty or invalid skinned geometry.");

    boundsMin = boundsMax = vertices.front().position;
    for (const auto& v : vertices) {
        boundsMin = glm::min(boundsMin, v.position);
        boundsMax = glm::max(boundsMax, v.position);
    }

    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(SkinnedVertex), vertices.data(), GL_STATIC_DRAW);

    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SkinnedVertex), reinterpret_cast<void*>(offsetof(SkinnedVertex, position)));
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(SkinnedVertex), reinterpret_cast<void*>(offsetof(SkinnedVertex, uv)));
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(SkinnedVertex), reinterpret_cast<void*>(offsetof(SkinnedVertex, normal)));
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(SkinnedVertex), reinterpret_cast<void*>(offsetof(SkinnedVertex, tangent)));
    // Integer joint indices (uvec4) — must use glVertexAttribIPointer, never glVertexAttribPointer!
    glVertexAttribIPointer(4, 4, GL_UNSIGNED_INT, sizeof(SkinnedVertex), reinterpret_cast<void*>(offsetof(SkinnedVertex, joints)));
    glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(SkinnedVertex), reinterpret_cast<void*>(offsetof(SkinnedVertex, weights)));

    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glEnableVertexAttribArray(3);
    glEnableVertexAttribArray(4);
    glEnableVertexAttribArray(5);

    if (!indices.empty()) {
        indexed = true;
        count = static_cast<unsigned int>(indices.size());
        glGenBuffers(1, &ebo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(std::uint32_t), indices.data(), GL_STATIC_DRAW);
    } else {
        indexed = false;
        count = static_cast<unsigned int>(vertices.size());
    }

    submeshes = inSubmeshes;

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

Model::~Model() { Release(); }

void Model::Release() {
    if (ebo) glDeleteBuffers(1, &ebo);
    if (vbo) glDeleteBuffers(1, &vbo);
    if (vao) glDeleteVertexArrays(1, &vao);
    ebo = vbo = vao = 0;
    count = 0;
    indexed = false;
    submeshes.clear();
}

Model::Model(Model&& o) noexcept { *this = std::move(o); }

Model& Model::operator=(Model&& o) noexcept {
    if (this != &o) {
        Release();
        shapeDeltas = std::move(o.shapeDeltas);
        vao = std::exchange(o.vao, 0);
        vbo = std::exchange(o.vbo, 0);
        ebo = std::exchange(o.ebo, 0);
        count = std::exchange(o.count, 0);
        indexed = std::exchange(o.indexed, false);
        boundsMin = o.boundsMin;
        boundsMax = o.boundsMax;
        submeshes = std::move(o.submeshes);
    }
    return *this;
}

void Model::DrawPrimitive(const SkinPrimitive& part) const {
    glBindVertexArray(vao);
    glDrawElements(GL_TRIANGLES, part.indexCount, GL_UNSIGNED_INT,
                   reinterpret_cast<void*>(sizeof(std::uint32_t) * part.firstIndex));
    glBindVertexArray(0);
}

void Model::Render() const {
    glBindVertexArray(vao);
    if (indexed) {
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(count), GL_UNSIGNED_INT, nullptr);
    } else {
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(count));
    }
    glBindVertexArray(0);
}

void Model::RenderSubMesh(std::size_t subMeshIndex) const {
    if (!indexed || subMeshIndex >= submeshes.size()) {
        Render();
        return;
    }
    const SkinnedSubMesh& sub = submeshes[subMeshIndex];
    if (sub.indexCount == 0) {
        return;
    }
    glBindVertexArray(vao);
    const std::uintptr_t byteOffset = static_cast<std::uintptr_t>(sub.indexOffset) * sizeof(std::uint32_t);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(sub.indexCount), GL_UNSIGNED_INT,
                   reinterpret_cast<const void*>(byteOffset));
    glBindVertexArray(0);
}
