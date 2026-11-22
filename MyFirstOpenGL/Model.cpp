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
    if (p.size() % 3 || uv.size() != p.size()/3*2 || n.size() != p.size())
        throw std::runtime_error("Incompatible model attributes.");
    std::vector<Vertex> result;
    for (size_t i=0; i<p.size()/3; ++i)
        result.push_back({{p[i*3],p[i*3+1],p[i*3+2]}, {uv[i*2],uv[i*2+1]}, {n[i*3],n[i*3+1],n[i*3+2]}});
    return result;
}
}
Model::Model(const std::vector<float>& p, const std::vector<float>& uv, const std::vector<float>& n)
    : Model(Convert(p,uv,n)) {}
Model::Model(const std::vector<Vertex>& vertices) {
    if (vertices.empty() || vertices.size()%3 || vertices.size() > std::numeric_limits<GLsizei>::max())
        throw std::runtime_error("Empty or invalid geometry.");
    count = static_cast<unsigned int>(vertices.size());
    boundsMin = boundsMax = vertices.front().position;
    for (const auto& v : vertices) {
        boundsMin = glm::min(boundsMin, v.position);
        boundsMax = glm::max(boundsMax, v.position);
    }
    glGenVertexArrays(1,&vao); glGenBuffers(1,&vbo);
    glBindVertexArray(vao); glBindBuffer(GL_ARRAY_BUFFER,vbo);
    glBufferData(GL_ARRAY_BUFFER,vertices.size()*sizeof(Vertex),vertices.data(),GL_STATIC_DRAW);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsetof(Vertex,position)));
    glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsetof(Vertex,uv)));
    glVertexAttribPointer(2,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsetof(Vertex,normal)));
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1); glEnableVertexAttribArray(2);
    glBindVertexArray(0); glBindBuffer(GL_ARRAY_BUFFER,0);
}
namespace {
    std::vector<Vertex> SkinBase(const std::vector<SkinnedVertex>& vertices){std::vector<Vertex> result;result.reserve(vertices.size());for(const auto& v:vertices)result.push_back({v.position,v.uv,v.normal});return result;}
}

Model::Model(const std::vector<SkinnedVertex>& vertices):Model(SkinBase(vertices)){
    glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,vbo);glBufferData(GL_ARRAY_BUFFER,vertices.size()*sizeof(SkinnedVertex),vertices.data(),GL_STATIC_DRAW);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(SkinnedVertex),reinterpret_cast<void*>(offsetof(SkinnedVertex,position)));
    glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,sizeof(SkinnedVertex),reinterpret_cast<void*>(offsetof(SkinnedVertex,uv)));
    glVertexAttribPointer(2,3,GL_FLOAT,GL_FALSE,sizeof(SkinnedVertex),reinterpret_cast<void*>(offsetof(SkinnedVertex,normal)));
    glVertexAttribPointer(3,4,GL_FLOAT,GL_FALSE,sizeof(SkinnedVertex),reinterpret_cast<void*>(offsetof(SkinnedVertex,joints)));
    glVertexAttribPointer(4,4,GL_FLOAT,GL_FALSE,sizeof(SkinnedVertex),reinterpret_cast<void*>(offsetof(SkinnedVertex,weights)));
    glEnableVertexAttribArray(3);glEnableVertexAttribArray(4);glBindVertexArray(0);glBindBuffer(GL_ARRAY_BUFFER,0);
}
Model::~Model() { Release(); }

void Model::Release() {
    if (vbo) glDeleteBuffers(1,&vbo);
    if (vao) glDeleteVertexArrays(1,&vao);
    vbo = vao = 0; count = 0;
}
Model::Model(Model&& o) noexcept { *this = std::move(o); }

Model& Model::operator=(Model&& o) noexcept {
    if (this != &o) {
        Release();
        vao = std::exchange(o.vao,0); vbo = std::exchange(o.vbo,0); count = std::exchange(o.count,0);
        boundsMin = o.boundsMin; boundsMax = o.boundsMax;
    }
    return *this;
}
void Model::Render() const { glBindVertexArray(vao); glDrawArrays(GL_TRIANGLES,0,count); glBindVertexArray(0); }
