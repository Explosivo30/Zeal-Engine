#pragma once
#include "../EngineRuntimeZeal/ZealConstants.h"
#include "Scene.h"
#include <filesystem>
#include <memory>
#include <atomic>
class AssetManager;
struct PhysicsBuildProgress {
    std::atomic_bool cancel{false};
    std::atomic_size_t completed{0},total{0};
};
struct PlayerInput {
    glm::vec2 move{0.f};
    float yaw = ZealConstants::Editor::PlayerInput::DefaultYaw;
    bool jumpPressed=false,crouch=false,walk=false;
};
class PlayerController {
public:
    PlayerController(const Scene& scene,const std::filesystem::path& assetRoot,uint32_t owner,
                     const std::shared_ptr<PhysicsBuildProgress>& progress={},
                     AssetManager* assetManager=nullptr);
    ~PlayerController();
    PlayerController(const PlayerController&)=delete;
    PlayerController& operator=(const PlayerController&)=delete;
    void Update(float dt,const PlayerInput& input);
    void Respawn();
    std::optional<glm::vec3> TraceStatic(const glm::vec3& start,const glm::vec3& end) const;
    glm::vec3 Feet() const;
    glm::vec3 Eye() const;
    glm::vec3 Velocity() const;
    bool Grounded() const;
    bool Crouched() const;
    size_t ColliderCount() const;
    const PlayerComponent& Settings() const;
private:
    struct State;
    std::unique_ptr<State> state;
};
