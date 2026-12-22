#pragma once

#include "ZealConstants.h"
#include <glm.hpp>

#include <cstdint>
#include <string>

// Defines walkable NavMesh bake parameters and baked .zealnav asset reference for a Scene
struct NavMeshSurfaceComponent {
    bool enabled = true;
    float agentRadius = ZealConstants::NavMeshSurface::DefaultAgentRadius;
    float agentHeight = ZealConstants::NavMeshSurface::DefaultAgentHeight;
    float maxSlope = ZealConstants::NavMeshSurface::DefaultMaxSlope;
    float maxClimb = ZealConstants::NavMeshSurface::DefaultMaxClimb;
    float cellSize = ZealConstants::NavMeshSurface::DefaultCellSize;
    float cellHeight = ZealConstants::NavMeshSurface::DefaultCellHeight;
    bool useBounds = false;
    glm::vec3 boundsCenter{0.0f};
    glm::vec3 boundsSize{60.0f, 30.0f, 60.0f};
    bool showDebugMesh = true;
    std::string bakedAsset;
};

// Autonomous navigation agent steered on the baked NavMesh with local crowd avoidance
struct NavMeshAgentComponent {
    bool enabled = true;
    float speed = ZealConstants::NavMeshAgent::DefaultSpeed;
    float acceleration = ZealConstants::NavMeshAgent::DefaultAcceleration;
    float angularSpeed = ZealConstants::NavMeshAgent::DefaultAngularSpeed;
    float radius = ZealConstants::NavMeshAgent::DefaultRadius;
    float height = ZealConstants::NavMeshAgent::DefaultHeight;
    float stoppingDistance = ZealConstants::NavMeshAgent::DefaultStoppingDistance;
    bool autoBraking = true;
    bool updateRotation = true;
    int avoidanceQuality = ZealConstants::NavMeshAgent::DefaultAvoidanceQuality;
    std::uint32_t timeChannel = 2; // TimeChannels::Enemies by default
};
