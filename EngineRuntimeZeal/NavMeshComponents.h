#pragma once

#include <glm.hpp>

#include <cstdint>
#include <string>

// Defines walkable NavMesh bake parameters and baked .zealnav asset reference for a Scene
struct NavMeshSurfaceComponent {
    bool enabled = true;
    float agentRadius = 0.4f;
    float agentHeight = 1.8f;
    float maxSlope = 45.0f;
    float maxClimb = 0.4f;
    float cellSize = 0.25f;
    float cellHeight = 0.2f;
    bool useBounds = false;
    glm::vec3 boundsCenter{0.0f};
    glm::vec3 boundsSize{60.0f, 30.0f, 60.0f};
    bool showDebugMesh = true;
    std::string bakedAsset;
};

// Autonomous navigation agent steered on the baked NavMesh with local crowd avoidance
struct NavMeshAgentComponent {
    bool enabled = true;
    float speed = 3.5f;
    float acceleration = 8.0f;
    float angularSpeed = 360.0f;
    float radius = 0.4f;
    float height = 1.8f;
    float stoppingDistance = 0.25f;
    bool autoBraking = true;
    bool updateRotation = true;
    int avoidanceQuality = 2;
    std::uint32_t timeChannel = 2; // TimeChannels::Enemies by default
};
