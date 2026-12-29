#pragma once

// Shared C++17 constants. Inspector limits may differ from serialized scene limits.
namespace ZealConstants {

namespace Animation {
    inline constexpr int DocumentVersion = 1;
    inline constexpr int FramesPerSecond = 30;
    inline constexpr int VoiceRate = 16000;
    inline constexpr int VoiceWindow = 320;
    inline constexpr float VoiceGate = 0.012f;
    inline constexpr float VoiceGain = 6.0f;
    inline constexpr float ReachEpsilon = 0.00001f;
    inline constexpr int MaxUndoSteps = 64;
    inline constexpr unsigned int SkinBinding = 0;
    inline constexpr unsigned int DeltaBinding = 2;
    inline constexpr unsigned int WeightBinding = 3;
    inline const float CrossFadeSeconds = 0.25f;
    inline const float MinKeySpan = 0.00001f;
    inline const float MinWeightSum = 0.00001f;
}

namespace AnimationEvent {
    inline const float DefaultTime = 0.0f;
    inline const float MaxTime = 100000.0f;
    inline const float MinTime = 0.0f;
}

namespace Animator {
    inline const float CrossFadeSeconds = 0.15f;
    inline const float MaxCurrentTime = 100000.0f;
    inline const float MaxDefaultCrossFade = 10.0f;
    inline const float MaxSpeed = 10.0f;
    inline const float MinCurrentTime = 0.0f;
    inline const float MinDefaultCrossFade = 0.0f;
    inline const float MinSpeed = -10.0f;
}

namespace Audio {
    inline const float DefaultDuckScale = 0.35f;
    inline const int DefaultVoiceCount = 32;
    inline const int LowestPriority = 255;
    inline const int MaxBusDepth = 16;
    inline const double MaxDistanceScore = 4000.0;
    inline const float MinCueWeight = 0.001f;
    inline const float OcclusionRayInset = 0.1f;
    inline const double OneShotBias = 5000.0;
    inline const double PriorityWeight = 100000.0;
    inline const int SampleRateHz = 48000;
}

namespace AudioListener {
    inline const float DefaultMasterGain = 1.0f;
    inline const float MaxMasterGain = 2.0f;
    inline const float MinMasterGain = 0.0f;
}

namespace AudioSource {
    inline const float DefaultMaxDistance = 35.0f;
    inline const float DefaultMinDistance = 1.0f;
    inline const float DefaultOcclusionLowPassHz = 800.0f;
    inline const float DefaultOcclusionVolumeScale = 0.45f;
    inline const float DefaultPitch = 1.0f;
    inline const int DefaultPriority = 128;
    inline const float DefaultSpatialBlend = 1.0f;
    inline const float DefaultVolume = 1.0f;
    inline const float FarDistanceCeiling = 10000.0f;
    inline const float MaxOcclusionLowPassHz = 20000.0f;
    inline const float MaxOcclusionVolumeScale = 1.0f;
    inline const float MaxPitch = 4.0f;
    inline const float MaxSpatialBlend = 1.0f;
    inline const float MaxVolume = 2.0f;
    inline const float MinOcclusionLowPassHz = 100.0f;
    inline const float MinOcclusionVolumeScale = 0.05f;
    inline const float MinPitch = 0.1f;
    inline const float MinSpatialBlend = 0.0f;
    inline const float MinVolume = 0.0f;
    inline const float NearDistanceCeiling = 10000.0f;
    inline const float NearDistanceFloor = 0.01f;
}

namespace AudioSource::Inspector {
    inline const float NearDistanceCeiling = 1000.0f;
}

namespace Buffers::AssetField {
    inline const int GuidCapacity = 128;
    inline const int KeyCapacity = 256;
    inline const int SPickerSearchCapacity = 128;
}

namespace Buffers::BuildGameDialog {
    inline const int AppNameBufCapacity = 128;
    inline const int CompanyBufCapacity = 128;
    inline const int ExeNameBufCapacity = 128;
    inline const int IconAssetBufCapacity = 256;
    inline const int OutputRootBufCapacity = 256;
    inline const int VersionBufCapacity = 32;
}

namespace Buffers::CollabPeerBridge {
    inline const int ChunkCapacity = 512;
}

namespace Buffers::ComponentInspectorDrawer {
    inline const int BufCapacity = 256;
}

namespace Buffers::CrashHandler {
    inline const int BufCapacity = 32;
}

namespace Buffers::Editor {
    inline const int AddComponentFilterCapacity = 64;
    inline const int AssetPickerFilterCapacity = 64;
    inline const int CollabHostCapacity = 64;
    inline const int CollabJoinCodeCapacity = 64;
    inline const int CollabUserNameCapacity = 48;
    inline const int CommandPaletteFilterCapacity = 128;
    inline const int ConsoleSearchCapacity = 128;
    inline const int FilterCapacity = 128;
    inline const int HierarchyFilterCapacity = 128;
    inline const int HierarchyRenameBufCapacity = 128;
    inline const int NewScriptNameCapacity = 64;
    inline const int PeerSignalHostCapacity = 128;
    inline const int PeerSignalPathCapacity = 64;
    inline const int PeerStunUrlCapacity = 128;
    inline const int PeerTurnCredCapacity = 128;
    inline const int PeerTurnUrlCapacity = 256;
    inline const int PeerTurnUserCapacity = 128;
    inline const int PrefabNameCapacity = 128;
    inline const int ProfilerBtnBufCapacity = 64;
    inline const int ProjectCreateBufCapacity = 128;
    inline const int ProjectRenameBufCapacity = 128;
    inline const int SceneNameCapacity = 128;
}

namespace Buffers::GpuCuller {
    inline const int PtrBufCapacity = 48;
}

namespace Buffers::Impostor {
    inline const int HashBufCapacity = 16;
}

namespace Buffers::InspectorComponents {
    inline const int ClipBufCapacity = 64;
    inline const int NameBufCapacity = 96;
}

namespace Buffers::InspectorPanel {
    inline const int NameCapacity = 128;
    inline const int TagBufCapacity = 64;
}

namespace Buffers::LiveScripts {
    inline const int BufferCapacity = 1024;
    inline const int OverridePathCapacity = 32768;
}

namespace Buffers::MaterialsInspector {
    inline const int FragBufCapacity = 256;
    inline const int VertBufCapacity = 256;
}

namespace Buffers::Platform {
    inline const int PathCapacity = 32768;
    inline const int SelectedPathCapacity = 32768;
}

namespace Buffers::ProfilerPanel {
    inline const int AppBufCapacity = 32;
    inline const int MidLabelCapacity = 32;
    inline const int ProcBufCapacity = 32;
    inline const int SysTotBufCapacity = 32;
    inline const int SysUsedBufCapacity = 32;
    inline const int TotBufCapacity = 32;
    inline const int UsedBufCapacity = 32;
}

namespace Buffers::ProjectPanel {
    inline const int CountBufCapacity = 16;
}

namespace Buffers::Renderer {
    inline const int HeaderCapacity = 18;
}

namespace Buffers::ScriptInspector {
    inline const int BufferCapacity = 256;
}

namespace Buffers::ViewportPanel {
    inline const int SpeedBufCapacity = 48;
}

namespace Camera {
    inline const float DefaultFarPlane = 100.0f;
    inline const float DefaultFocalLengthMm = 35.0f;
    inline const float DefaultFov = 60.0f;
    inline const float DefaultMoveSpeed = 3.0f;
    inline const float DefaultNearPlane = 0.1f;
    inline const float DefaultSensorHeightMm = 24.0f;
    inline const float MaxFarPlane = 100000.0f;
    inline const float MaxFocalLengthMm = 300.0f;
    inline const float MaxFov = 120.0f;
    inline const float MaxMoveSpeed = 1000.0f;
    inline const float MaxNearPlane = 1000.0f;
    inline const float MaxSensorHeightMm = 70.0f;
    inline const float MinFocalLengthMm = 8.0f;
    inline const float MinFov = 10.0f;
    inline const float MinMoveSpeed = 0.01f;
    inline const float MinNearPlane = 0.00001f;
    inline const float MinSensorHeightMm = 4.0f;
    inline const float PitchLimitDegrees = 89.0f;
}

namespace Camera::Inspector {
    inline const float MaxFarPlane = 10000.0f;
    inline const float MaxFocalLengthMm = 200.0f;
    inline const float MaxSensorHeightMm = 50.0f;
    inline const float MinFocalLengthMm = 12.0f;
    inline const float MinNearPlane = 0.01f;
    inline const float MinSensorHeightMm = 8.0f;
}

namespace CameraView {
    inline const float DefaultAperture = 2.8f;
    inline const float DefaultFarPlane = 1000.0f;
    inline const float DefaultFocusDistance = 10.0f;
    inline const float DefaultFovDegrees = 55.0f;
    inline const float DefaultNearPlane = 0.05f;
}

namespace Canvas {
    inline const float MaxMatchWidthOrHeight = 1.0f;
    inline const float MinMatchWidthOrHeight = 0.0f;
}

namespace Collaboration {
    inline const int DefaultCollabPort = 9876;
    inline const int MaxPeerNameLength = 48;
    inline const int MaxPort = 65535;
    inline const double PresenceFadeDuration = 5.0;
    inline const double PresenceFadeStart = 10.0;
    inline const double PresenceIntervalSeconds = 0.05;
    inline const double PresenceLifetime = 15.0;
}

namespace Collider {
    inline const float DefaultHeight = 2.0f;
    inline const float DefaultRadius = 0.5f;
    inline const float MaxHeight = 1000.0f;
    inline const float MaxRadius = 1000.0f;
    inline const float MinHeight = 0.02f;
    inline const float MinRadius = 0.01f;
}

namespace DayNightCycle {
    inline const float DefaultAngle = 0.0f;
    inline const float DefaultDuration = 60.0f;
    inline const float DefaultRadius = 40.0f;
    inline const float MaxAngle = 360.0f;
    inline const float MaxDuration = 100000.0f;
    inline const float MaxRadius = 100000.0f;
    inline const float MinAngle = 0.0f;
    inline const float MinDuration = 0.1f;
    inline const float MinRadius = 0.01f;
}

namespace Decal {
    inline const float DefaultNormalAngleFade = 0.25f;
    inline const float MaxNormalAngleFade = 1.0f;
    inline const float MaxOpacity = 1.0f;
    inline const float MinNormalAngleFade = -1.0f;
    inline const float MinOpacity = 0.0f;
}

namespace Decal::Inspector {
    inline const float MaxNormalAngleFade = 0.9f;
    inline const float MinNormalAngleFade = -0.5f;
}

namespace Display {
    inline const int DefaultRefreshHz = 60;
    inline const int FullHdHeight = 1080;
    inline const int FullHdWidth = 1920;
    inline const int HdHeight = 720;
    inline const int HdWidth = 1280;
    inline const int MaxHeight = 4320;
    inline const int MaxWidth = 7680;
    inline const int MinBootHeight = 240;
    inline const int MinBootWidth = 320;
    inline const int MinHeight = 360;
    inline const int MinWidth = 640;
    inline const int QhdHeight = 1440;
    inline const int QhdWidth = 2560;
}

namespace Editor {
    inline const int MaxAutosaveMinutes = 60;
    inline const int MessageLimit = 300;
    inline const float ToastSeconds = 3.0f;
}

namespace Editor::AssetFieldOptions {
    inline const float DefaultPreviewSize = 22.0f;
}

namespace Editor::Camera {
    inline const float DefaultFarPlane = 1000.0f;
    inline const float DefaultFov = 55.0f;
    inline const float DefaultNearPlane = 0.05f;
    inline const float DefaultPitch = -22.0f;
    inline const float DefaultSpeed = 7.0f;
    inline const float DefaultYaw = -125.0f;
}

namespace Editor::CollabPeerSettings {
    inline const int DefaultSignalingPort = 443;
}

namespace Editor::ComponentInspectorDrawer {
    inline const float MaxFloat = 0.0f;
    inline const float MinFloat = 0.0f;
    inline const float StepFloat = 0.05f;
    inline const float StepInteger = 0.25f;
}

namespace Editor::ImpostorInspector {
    inline const float MaxImpThreshold = 0.40f;
    inline const float MinImpThreshold = 0.01f;
}

namespace Editor::InspectorComponents {
    inline const float MaxAnimCrossFade = 3.0f;
    inline const float MaxAnimSpeed = 5.0f;
    inline const float MinAnimCrossFade = 0.0f;
    inline const float MinAnimScrub = 0.0f;
    inline const float MinAnimSpeed = -5.0f;
    inline const float MinEvTime = 0.0f;
    inline const float StepAnimCrossFade = 0.01f;
    inline const float StepAnimSpeed = 0.05f;
    inline const float StepEvTime = 0.01f;
}

namespace Editor::InspectorPanel {
    inline const float MaxAlphaCutoff = 1.0f;
    inline const float MaxEmission = 10.0f;
    inline const float MinAlphaCutoff = 0.0f;
    inline const float MinEmission = 0.0f;
}

namespace Editor::MaterialsInspector {
    inline const float MaxMatEmissiveInt = 50.0f;
    inline const float MinMatEmissiveInt = 0.0f;
    inline const float StepMatEmissiveInt = 0.1f;
}

namespace Editor::Physics {
    inline const float EyeHeightResponse = 12.0f;
    inline const int MaxBodies = 10000;
    inline const int MaxBodyPairs = 20000;
    inline const int MaxContacts = 20000;
    inline const double MaxFrameSeconds = 0.25;
    inline const int RespawnHeight = -35;
}

namespace Editor::PlayerInput {
    inline const float DefaultYaw = -90.0f;
}

namespace Editor::Preferences {
    inline const int DefaultAutosaveIntervalMinutes = 5;
    inline const float DefaultRounding = 5.0f;
    inline const float DefaultThumbnailSize = 96.0f;
    inline const int MaxAutosaveMin = 30;
    inline const float MaxRounding = 8.0f;
    inline const float MaxSurfaceLift = 0.055f;
    inline const int MinAutosaveMin = 1;
    inline const float MinRounding = 2.0f;
    inline const float MinSurfaceLift = -0.025f;
}

namespace Editor::ProjectPanel {
    inline const float MaxThumbSize = 156.0f;
    inline const float MinThumbSize = 68.0f;
}

namespace Editor::Renderer {
    inline const float DefaultBloomIntensity = 0.35f;
    inline const float DefaultSsaoBias = 0.025f;
    inline const float DefaultSsaoPower = 1.4f;
    inline const float DefaultSsaoRadius = 0.65f;
}

namespace Editor::SceneSettingsPanel {
    inline const float MaxAmbientIntensity = 4.0f;
    inline const float MaxBloomIntensity = 2.0f;
    inline const float MaxBloomThreshold = 4.0f;
    inline const float MaxCycleDuration = 10000.0f;
    inline const float MaxDayAngleDegrees = 360.0f;
    inline const float MaxExposure = 3.0f;
    inline const float MaxFogBaseHeight = 200.0f;
    inline const float MaxFogDensity = 0.12f;
    inline const float MaxFogFalloff = 0.6f;
    inline const float MaxFogOpacity = 1.0f;
    inline const float MaxFogSkyBlend = 1.0f;
    inline const float MaxFogStart = 250.0f;
    inline const float MaxFogSunGlow = 2.0f;
    inline const float MaxImpostorDistanceScale = 4.0f;
    inline const float MinAmbientIntensity = 0.0f;
    inline const float MinBloomIntensity = 0.0f;
    inline const float MinBloomThreshold = 0.2f;
    inline const float MinCycleDuration = 0.1f;
    inline const float MinDayAngleDegrees = 0.0f;
    inline const float MinExposure = 0.2f;
    inline const float MinFogBaseHeight = -200.0f;
    inline const float MinFogDensity = 0.0f;
    inline const float MinFogFalloff = 0.0f;
    inline const float MinFogOpacity = 0.0f;
    inline const float MinFogSkyBlend = 0.0f;
    inline const float MinFogStart = 0.0f;
    inline const float MinFogSunGlow = 0.0f;
    inline const float MinImpostorDistanceScale = 0.25f;
    inline const float StepCycleDuration = 0.5f;
    inline const float StepFogBaseHeight = 0.25f;
    inline const float StepFogStart = 0.5f;
}

namespace Editor::Viewport {
    inline const float MouseSensitivity = 0.30f;
}

namespace Editor::ViewportPanel {
    inline const float MaxSnap = 100.0f;
    inline const float MinSnap = 0.1f;
    inline const float StepSnap = 0.1f;
}

namespace GameObject {
    inline const float DefaultAlphaCutoff = 0.0f;
    inline const float DefaultEmission = 0.0f;
    inline const float DefaultTimeScale = 1.0f;
    inline const float MaxAlphaCutoff = 1.0f;
    inline const float MaxEmission = 100.0f;
    inline const float MaxTimeScale = 100.0f;
    inline const float MinAlphaCutoff = 0.0f;
    inline const float MinEmission = 0.0f;
    inline const float MinTimeScale = 0.0f;
}

namespace GameSettings {
    inline const float DefaultFov = 60.0f;
    inline const float DefaultMouseSensitivity = 0.16f;
    inline const float DefaultMusicVolume = 0.8f;
    inline const int DefaultQualityPreset = 2;
}

namespace GpuMesh {
    inline const float DefaultBoundsRadius = 0.866f;
}

namespace Image {
    inline const float MaxBorderWidth = 32.0f;
    inline const float MaxCornerRadius = 256.0f;
    inline const float MaxFillAmount = 1.0f;
    inline const float MinBorderWidth = 0.0f;
    inline const float MinCornerRadius = 0.0f;
    inline const float MinFillAmount = 0.0f;
}

namespace ImpostorAsset {
    inline const int DefaultAtlasSize = 1024;
    inline const float DefaultBoundsRadius = 0.866f;
    inline const int DefaultGridSize = 8;
    inline const float DefaultRoughness = 0.65f;
    inline const float DefaultScreenSizeThreshold = 0.08f;
}

namespace ImpostorBakeSettings {
    inline const int DefaultAtlasSize = 1024;
    inline const int DefaultDilationPixels = 4;
    inline const int DefaultGridSize = 8;
    inline const float DefaultScreenSizeThreshold = 0.08f;
}

namespace Joint {
    inline const float DefaultLimitMax = 45.0f;
    inline const float DefaultLimitMin = -45.0f;
    inline const float DefaultMotorMaxForce = 50.0f;
    inline const float DefaultSpringDamping = 0.5f;
    inline const float DefaultSpringFrequency = 2.0f;
    inline const float MaxBreakForce = 10000000.0f;
    inline const float MaxLimitMax = 100000.0f;
    inline const float MaxLimitMin = 100000.0f;
    inline const float MaxMotorMaxForce = 1000000.0f;
    inline const float MaxMotorTargetVelocity = 10000.0f;
    inline const float MaxSpringDamping = 100.0f;
    inline const float MaxSpringFrequency = 1000.0f;
    inline const float MinBreakForce = 0.0f;
    inline const float MinLimitMax = -100000.0f;
    inline const float MinLimitMin = -100000.0f;
    inline const float MinMotorMaxForce = 0.0f;
    inline const float MinMotorTargetVelocity = -10000.0f;
    inline const float MinSpringDamping = 0.0f;
    inline const float MinSpringFrequency = 0.0f;
}

namespace Joint::Inspector {
    inline const float MaxBreakForce = 1000000.0f;
    inline const float MaxMotorMaxForce = 100000.0f;
    inline const float MaxSpringDamping = 10.0f;
    inline const float MaxSpringFrequency = 100.0f;
}

namespace Light {
    inline const float DefaultInnerAngle = 10.0f;
    inline const float DefaultIntensity = 1.0f;
    inline const float DefaultOuterAngle = 15.0f;
    inline const float DefaultRange = 15.0f;
    inline const float MaxInnerAngle = 89.8f;
    inline const float MaxIntensity = 1000.0f;
    inline const float MaxOuterAngle = 89.9f;
    inline const float MaxRange = 100000.0f;
    inline const float MinInnerAngle = 0.1f;
    inline const float MinIntensity = 0.0f;
    inline const float MinRange = 0.01f;
}

namespace Light::Inspector {
    inline const float MaxIntensity = 100.0f;
    inline const float MaxRange = 10000.0f;
}

namespace MaterialAsset {
    inline const float DefaultAlphaCutoff = 0.5f;
    inline const float DefaultAoStrength = 1.0f;
    inline const float DefaultMetallic = 0.0f;
    inline const float DefaultNormalScale = 1.0f;
    inline const float DefaultRimStrength = 0.25f;
    inline const float DefaultRoughness = 0.5f;
    inline const float DefaultToonSmoothness = 0.06f;
    inline const int DefaultToonSteps = 3;
    inline const float MaxAlphaCutoff = 1.0f;
    inline const float MaxAoStrength = 1.0f;
    inline const float MaxMetallic = 1.0f;
    inline const float MaxNormalScale = 4.0f;
    inline const float MaxRimStrength = 2.0f;
    inline const float MaxRoughness = 1.0f;
    inline const float MaxToonSmoothness = 0.5f;
    inline const int MaxToonSteps = 12;
    inline const float MinAlphaCutoff = 0.0f;
    inline const float MinAoStrength = 0.0f;
    inline const float MinMetallic = 0.0f;
    inline const float MinNormalScale = 0.0f;
    inline const float MinRimStrength = 0.0f;
    inline const float MinRoughness = 0.04f;
    inline const float MinToonSmoothness = 0.001f;
    inline const int MinToonSteps = 1;
}

namespace MeshAsset {
    inline const float DefaultBoundsRadius = 0.866f;
}

namespace NavMeshAgent {
    inline const float DefaultAcceleration = 8.0f;
    inline const float DefaultAngularSpeed = 360.0f;
    inline const int DefaultAvoidanceQuality = 2;
    inline const float DefaultHeight = 1.8f;
    inline const float DefaultRadius = 0.4f;
    inline const float DefaultSpeed = 3.5f;
    inline const float DefaultStoppingDistance = 0.25f;
    inline const float MaxAcceleration = 100.0f;
    inline const float MaxAngularSpeed = 1080.0f;
    inline const float MaxHeight = 10.0f;
    inline const float MaxRadius = 5.0f;
    inline const float MaxSpeed = 50.0f;
    inline const float MaxStoppingDistance = 20.0f;
    inline const float MinAcceleration = 0.1f;
    inline const float MinAngularSpeed = 0.0f;
    inline const float MinHeight = 0.4f;
    inline const float MinRadius = 0.1f;
    inline const float MinSpeed = 0.0f;
    inline const float MinStoppingDistance = 0.0f;
}

namespace NavMeshSurface {
    inline const float ClimbCeiling = 3.0f;
    inline const float ClimbFloor = 0.05f;
    inline const float DefaultAgentHeight = 1.8f;
    inline const float DefaultAgentRadius = 0.4f;
    inline const float DefaultCellHeight = 0.2f;
    inline const float DefaultCellSize = 0.25f;
    inline const float DefaultMaxClimb = 0.4f;
    inline const float DefaultMaxSlope = 45.0f;
    inline const float MaxAgentHeight = 10.0f;
    inline const float MaxAgentRadius = 5.0f;
    inline const float MaxCellHeight = 1.0f;
    inline const float MaxCellSize = 1.5f;
    inline const float MinAgentHeight = 0.4f;
    inline const float MinAgentRadius = 0.1f;
    inline const float MinCellHeight = 0.05f;
    inline const float MinCellSize = 0.05f;
    inline const float SlopeCeiling = 80.0f;
    inline const float SlopeFloor = 5.0f;
}

namespace OpenGL {
    inline const int Major = 4;
    inline const int Minor = 6;
}

namespace ParticleBurst {
    inline const int DefaultCount = 20;
    inline const float DefaultTime = 0.0f;
    inline const float MaxTime = 10000.0f;
    inline const float MinTime = 0.0f;
}

namespace ParticleSystem {
    inline const int CapacityLimit = 10000;
    inline const float ColorGamma = 2.2f;
    inline const float DefaultDuration = 5.0f;
    inline const float DefaultEmissionRate = 25.0f;
    inline const float DefaultEmissiveBoost = 2.5f;
    inline const float DefaultEndSize = 0.05f;
    inline const float DefaultGravity = -4.5f;
    inline const int DefaultMaxParticles = 256;
    inline const float DefaultShapeAngleDegrees = 25.0f;
    inline const float DefaultShapeRadius = 0.35f;
    inline const float DefaultStartLifetimeMax = 1.6f;
    inline const float DefaultStartLifetimeMin = 0.8f;
    inline const float DefaultStartSize = 0.25f;
    inline const float DefaultStartSpeedMax = 3.5f;
    inline const float DefaultStartSpeedMin = 1.5f;
    inline const float MaxDuration = 10000.0f;
    inline const float MaxEmissionRate = 5000.0f;
    inline const float MaxEmissiveBoost = 50.0f;
    inline const float MaxEndSize = 50.0f;
    inline const float MaxGravity = 100.0f;
    inline const float MaxShapeAngleDegrees = 89.0f;
    inline const float MaxShapeRadius = 100.0f;
    inline const float MaxSpawnAccumulator = 100000.0f;
    inline const float MaxStartLifetimeMax = 100.0f;
    inline const float MaxStartLifetimeMin = 100.0f;
    inline const float MaxStartSize = 50.0f;
    inline const float MaxStartSpeedMax = 200.0f;
    inline const float MaxStartSpeedMin = 200.0f;
    inline const float MinDuration = 0.05f;
    inline const float MinEmissionRate = 0.0f;
    inline const float MinEmissiveBoost = 0.0f;
    inline const float MinEndSize = 0.005f;
    inline const float MinGravity = -100.0f;
    inline const float MinLifetimeSeconds = 0.02f;
    inline const float MinShapeAngleDegrees = 0.0f;
    inline const float MinShapeRadius = 0.0f;
    inline const float MinStartLifetimeMax = 0.02f;
    inline const float MinStartLifetimeMin = 0.02f;
    inline const float MinStartSize = 0.005f;
    inline const float MinStartSpeedMax = 0.0f;
    inline const float MinStartSpeedMin = 0.0f;
}

namespace ParticleSystem::Inspector {
    inline const float MaxEmissionRate = 2000.0f;
    inline const float MaxEmissiveBoost = 20.0f;
    inline const float MaxEndSize = 20.0f;
    inline const float MaxGravity = 50.0f;
    inline const float MaxShapeRadius = 50.0f;
    inline const float MaxStartLifetimeMax = 60.0f;
    inline const float MaxStartLifetimeMin = 60.0f;
    inline const float MaxStartSize = 20.0f;
    inline const float MinEndSize = 0.01f;
    inline const float MinGravity = -50.0f;
    inline const float MinStartLifetimeMin = 0.05f;
    inline const float MinStartSize = 0.01f;
}

namespace Physics {
    inline const float GravityMagnitude = 9.81f;
    inline const float MinHalfExtent = 0.005f;
    inline const float MinMass = 0.001f;
    inline const float MinQueryRadius = 0.001f;
    inline const float MinWorldScale = 0.001f;
    inline const float RotationDotThreshold = 0.99999f;
    inline const int TempAllocatorBytes = 16 * 1024 * 1024;
}

namespace Player {
    inline const float FallbackNearPlane = 0.05f;
    inline const double IdleWaitSeconds = 0.05;
    inline const float MovementThreshold = 0.01f;
    inline const int SearchDepth = 5;
    inline const int SmokeClickDelayFrames = 2;
    inline const int SmokeFrames = 3;
    inline const int SsaoMinQuality = 2;
    inline const int WindowOffset = 100;
}

namespace PlayerController {
    inline const float DefaultAirAcceleration = 12.0f;
    inline const float DefaultAirSpeedCap = 0.76f;
    inline const float DefaultCrouchEyeHeight = 1.0f;
    inline const float DefaultCrouchHeight = 1.1f;
    inline const float DefaultCrouchSpeed = 1.9f;
    inline const float DefaultEyeHeight = 1.62f;
    inline const float DefaultFriction = 5.2f;
    inline const float DefaultGravity = 20.32f;
    inline const float DefaultGroundAcceleration = 10.0f;
    inline const float DefaultHeight = 1.8f;
    inline const float DefaultJumpSpeed = 6.8f;
    inline const float DefaultMaxSlope = 46.0f;
    inline const float DefaultRadius = 0.34f;
    inline const float DefaultSensitivity = 0.16f;
    inline const float DefaultSpeed = 6.35f;
    inline const float DefaultStepHeight = 0.3f;
    inline const float DefaultStopSpeed = 2.0f;
    inline const float DefaultWalkSpeed = 2.8f;
    inline const float MaxAirAcceleration = 100.0f;
    inline const float MaxAirSpeedCap = 30.0f;
    inline const float MaxFriction = 30.0f;
    inline const float MaxGravity = 60.0f;
    inline const float MaxGroundAcceleration = 100.0f;
    inline const float MaxHeight = 4.0f;
    inline const float MaxJumpSpeed = 20.0f;
    inline const float MaxRadius = 1.0f;
    inline const float MaxSensitivity = 2.0f;
    inline const float MaxSpeed = 30.0f;
    inline const float MaxStepHeight = 0.7f;
    inline const float MaxStopSpeed = 10.0f;
    inline const float MinAirAcceleration = 0.0f;
    inline const float MinAirSpeedCap = 0.0f;
    inline const float MinCrouchEyeHeight = 0.1f;
    inline const float MinCrouchSpeed = 0.1f;
    inline const float MinEyeHeight = 0.1f;
    inline const float MinFriction = 0.0f;
    inline const float MinGravity = 1.0f;
    inline const float MinGroundAcceleration = 0.1f;
    inline const float MinJumpSpeed = 0.0f;
    inline const float MinRadius = 0.1f;
    inline const float MinSensitivity = 0.01f;
    inline const float MinSpeed = 0.1f;
    inline const float MinStepHeight = 0.0f;
    inline const float MinStopSpeed = 0.0f;
    inline const float MinWalkSpeed = 0.1f;
    inline const float SlopeCeiling = 80.0f;
    inline const float SlopeFloor = 0.0f;
}

namespace PlayerController::Inspector {
    inline const float MaxRadius = 0.49f;
}

namespace Rendering {
    inline const float AlphaKeyScale = 1000.0f;
    inline const float BoundsPadding = 1.02f;
    inline const float ImpostorBlendFraction = 0.25f;
    inline const float MaterialThreshold = 0.001f;
    inline const float MaxFovDegrees = 175.0f;
    inline const float MaxScreenThreshold = 10.0f;
    inline const int MaxTargetSize = 4096;
    inline const float MinImpostorScale = 0.05f;
    inline const float MinLodBlend = 0.001f;
    inline const float MinLodDistance = 0.001f;
    inline const float MinScreenThreshold = 0.001f;
    inline const float MinSunDirectionLength = 0.001f;
    inline const float OpaqueAlpha = 0.999f;
    inline const float SunRange = 1000.0f;
}

namespace RigidBody {
    inline const float DefaultAngularDamping = 0.05f;
    inline const float DefaultFriction = 0.5f;
    inline const float DefaultLinearDamping = 0.05f;
    inline const float DefaultRestitution = 0.1f;
    inline const float MaxAngularDamping = 100.0f;
    inline const float MaxFriction = 10.0f;
    inline const float MaxGravityScale = 10.0f;
    inline const float MaxLinearDamping = 100.0f;
    inline const float MaxMass = 100000.0f;
    inline const float MaxRestitution = 1.0f;
    inline const float MinAngularDamping = 0.0f;
    inline const float MinFriction = 0.0f;
    inline const float MinGravityScale = -10.0f;
    inline const float MinLinearDamping = 0.0f;
    inline const float MinMass = 0.001f;
    inline const float MinRestitution = 0.0f;
}

namespace RigidBody::Inspector {
    inline const float MinMass = 0.01f;
}

namespace Scene {
    inline const int MaxHierarchyDepth = 128;
    inline const int MaxObjects = 10000;
    inline const float MaxScale = 10000.0f;
}

namespace SceneFog {
    inline const float DefaultDensity = 0.014f;
    inline const float DefaultHeightFalloff = 0.08f;
    inline const float DefaultMaxOpacity = 0.92f;
    inline const float DefaultSkyFogBlend = 0.65f;
    inline const float DefaultStartDistance = 12.0f;
    inline const float DefaultSunScatterIntensity = 0.45f;
    inline const float MaxBaseHeight = 1000.0f;
    inline const float MaxDensity = 2.0f;
    inline const float MaxHeightFalloff = 4.0f;
    inline const float MaxSkyFogBlend = 1.0f;
    inline const float MaxStartDistance = 1000.0f;
    inline const float MaxSunScatterIntensity = 4.0f;
    inline const float MinBaseHeight = -1000.0f;
    inline const float MinDensity = 0.0f;
    inline const float MinHeightFalloff = 0.0f;
    inline const float MinSkyFogBlend = 0.0f;
    inline const float MinStartDistance = 0.0f;
    inline const float MinSunScatterIntensity = 0.0f;
    inline const float OpacityCeiling = 1.0f;
    inline const float OpacityFloor = 0.0f;
}

namespace SceneLighting {
    inline const float DefaultAmbientIntensity = 0.18f;
}

namespace SceneView {
    inline const float DefaultFarPlane = 1000.0f;
    inline const float DefaultFov = 55.0f;
    inline const float DefaultNearPlane = 0.05f;
    inline const float DefaultPitch = -22.0f;
    inline const float DefaultYaw = -125.0f;
    inline const float MaxFov = 120.0f;
    inline const float MaxNearPlane = 1000.0f;
    inline const float MaxYaw = 100000.0f;
    inline const float MinFov = 10.0f;
    inline const float MinNearPlane = 0.00001f;
    inline const float MinYaw = -100000.0f;
}

namespace Settings {
    inline const float MaxFov = 120.0f;
    inline const float MaxMouseSensitivity = 2.0f;
    inline const int MaxQualityPreset = 3;
    inline const float MaxRenderScale = 2.0f;
    inline const float MaxVolume = 2.0f;
    inline const float MinFov = 40.0f;
    inline const float MinMouseSensitivity = 0.01f;
    inline const int MinQualityPreset = 0;
    inline const float MinRenderScale = 0.5f;
    inline const float MinVolume = 0.0f;
}

namespace SoundCueAsset {
    inline const float DefaultPitchMax = 1.05f;
    inline const float DefaultPitchMin = 0.95f;
    inline const int DefaultPriority = 128;
    inline const float DefaultVolumeMin = 0.9f;
}

namespace Text {
    inline const float MaxFontSize = 160.0f;
    inline const float MinFontSize = 8.0f;
}

namespace Time {
    inline const float FixedRateHz = 60.0f;
    inline const float MaxDeltaSeconds = 0.1f;
    inline const int MaxStepsPerFrame = 8;
    inline const float MillisecondsPerSecond = 1000.0f;
    inline const float SecondsPerMinute = 60.0f;
}

namespace UICanvas {
    inline const float DefaultMatchWidthOrHeight = 0.5f;
}

namespace UIDrawCommand {
    inline const float DefaultFontSize = 24.0f;
}

namespace UIFont {
    inline const float DefaultAscentPixels = 36.0f;
    inline const float DefaultBasePixelHeight = 48.0f;
    inline const float DefaultLineStepPixels = 48.0f;
}

namespace UISlider {
    inline const float DefaultValue = 0.5f;
}

namespace UIText {
    inline const float DefaultFontSize = 24.0f;
}

} // namespace ZealConstants
