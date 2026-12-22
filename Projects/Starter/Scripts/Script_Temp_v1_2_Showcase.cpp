#include "Component.h"
#include "Debug.h"
#include "Destruction.h"
#include "PhysicsWorld.h"
#include "UISystem.h"
#include "ZealTime.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace {

// Shared status line updated by DestructionListener and displayed by ShowcaseController.
std::string g_lastDestructionEvent;
int g_totalDetachedEvents = 0;

// Example component showing how to react to Zeal v1.2 destruction events.
class Temp_v1_2_DestructionListener : public Component {
public:
    using Component::Component;

    void OnEvent(const char* eventName, const void* payload) override {
        if (!eventName || !payload) {
            return;
        }
        if (std::strcmp(eventName, "Destruction.Fractured") == 0) {
            const auto* ev = static_cast<const DestructionFractureEvent*>(payload);
            char buf[160];
            std::snprintf(buf, sizeof(buf),
                          "Fractured %s (%u chunks, %u detached)",
                          gameObject.GetName().c_str(),
                          ev->chunkCount,
                          ev->detachedCount);
            g_lastDestructionEvent = buf;
            Debug::Log(buf);
        } else if (std::strcmp(eventName, "Destruction.ChunkDetached") == 0) {
            ++g_totalDetachedEvents;
        }
    }
};

// Temporary interactive showcase controller for Zeal Engine v1.2:
// - Voronoi Destruction + Support Graph (DEC03)
// - Selective Time Physics (DEC02) & PR07 chunk inheritance
class Temp_v1_2_ShowcaseController : public Component {
public:
    using Component::Component;

    void SerializeFields(FieldVisual& fields) override {
        fields.Header("Demo Targets");
        fields.Object("camera", "Main Camera", mainCameraRef);
        fields.Object("wall", "Wall (Rim Anchored)", wallRef);
        fields.Object("gear", "Steel gear (Blast)", gearRef);
        fields.Object("pillar", "Pillar (Bottom Anchored)", pillarRef);
        fields.Object("frozenBlock", "Block (Effects Channel)", frozenBlockRef);
        fields.Object("striker", "Striker (World 1.0x)", strikerRef);
        fields.Object("statusText", "HUD Status Text", statusTextRef);
        fields.Header("Camera Controls");
        fields.FloatRange("camSpeed", "Camera Move Speed", camSpeed, 1.0f, 25.0f);
    }

    void Start() override {
        gearHits = 0;
        g_lastDestructionEvent = "Ready. Press 6 three times.";
        g_totalDetachedEvents = 0;

        // Initialize Selective Time channels cleanly for the demo:
        // - Effects starts at 1.0x (toggle freeze with F, cycle speed with G)
        // - Enemies starts at 0.25x so the striker visibly slams a slow-motion stack (DEC02)
        effectsPresetIndex = 0; // 1.0x
        enemiesPresetIndex = 1; // 0.25x
        Time::SetChannelScale(TimeChannels::Effects, 1.0f);
        Time::SetChannelScale(TimeChannels::Enemies, 0.25f);
        Debug::Log("[Temp_v1_2] Showcase started. Keys: 1=Hole Wall, 2=Collapse Pillar, 3=Shatter Time Block, 4=Launch Striker, 5=Explosion, 6=Hit Steel Gear, F=Freeze Effects, G=Cycle Effects Speed, T=Cycle Enemies Speed.");
        RefreshHud();
    }

    void Update(float dt) override {
        // Use unscaled delta time so camera and HUD remain responsive regardless of global timeScale.
        const float uiDt = (Time::UnscaledDeltaTime() > 0.0f) ? Time::UnscaledDeltaTime() : dt;

        // Station 1: Punch a hole in the middle of the rim-anchored wall (Support Graph keeps rim Static, 0 drift).
        if (Input::GetKeyDown(Key::Digit1)) {
            if (auto wall = gameObject.GetTransform().FindTransform(wallRef)) {
                const Vector3 hit = wall->GetPosition() + Vector3(0.0f, 0.1f, 0.2f);
                Destruction::ApplyImpact(wall->GetGameObject().Id(), hit, Vector3(0.0f, 20.0f, -240.0f), 1.15f);
                Debug::DrawSphere(hit, 1.15f, {1.0f, 0.35f, 0.15f, 1.0f}, 0.65f, true, 16);
            }
        }

        // Station 2: Blast only the bottom of the pillar so iterative BFS detaches the upper tower.
        if (Input::GetKeyDown(Key::Digit2)) {
            if (auto pillar = gameObject.GetTransform().FindTransform(pillarRef)) {
                const Vector3 hit = pillar->GetPosition() + Vector3(0.0f, -1.75f, 0.55f);
                Destruction::ApplyImpact(pillar->GetGameObject().Id(), hit, Vector3(0.0f, 15.0f, -280.0f), 1.65f);
                Debug::DrawSphere(hit, 1.65f, {1.0f, 0.72f, 0.18f, 1.0f}, 0.65f, true, 16);
            }
        }

        // Station 3: Shatter the cyan block on TimeChannels::Effects (chunks inherit channel via PR07).
        if (Input::GetKeyDown(Key::Digit3)) {
            if (auto block = gameObject.GetTransform().FindTransform(frozenBlockRef)) {
                const Vector3 center = block->GetPosition();
                Destruction::ApplyImpact(block->GetGameObject().Id(), center, Vector3(0.0f, 45.0f, -140.0f), 2.8f);
                // Also apply a radial burst so frozen shards hang in a dramatic shockwave sphere!
                Destruction::ApplyExplosion(center + Vector3(0.0f, 0.0f, 0.25f), 2.6f, 95.0f);
                Debug::DrawSphere(center, 2.0f, {0.25f, 0.90f, 1.0f, 1.0f}, 0.65f, true, 16);
            }
        }

        // Station 4: Reset and fire normal-time striker (1.0x) into the slow-motion Enemies stack (DEC02).
        if (Input::GetKeyDown(Key::Digit4)) {
            if (auto striker = gameObject.GetTransform().FindTransform(strikerRef)) {
                const std::uint32_t id = striker->GetGameObject().Id();
                Physics::MovePosition(id, Vector3(10.8f, 1.35f, 0.0f));
                Physics::SetVelocity(id, Vector3(-16.5f, 1.4f, 0.0f));
                g_lastDestructionEvent = "Launched 1.0x striker into Enemies stack";
            }
        }

        // Global radial explosion across all stations.
        if (Input::GetKeyDown(Key::Digit5)) {
            const Vector3 center(0.5f, 2.1f, 0.5f);
            Destruction::ApplyExplosion(center, 9.5f, 220.0f);
            Debug::DrawSphere(center, 2.5f, {1.0f, 0.92f, 0.25f, 1.0f}, 0.75f, true, 18);
            g_lastDestructionEvent = "Radial explosion at (0.5, 2.1, 0.5)";
        }

        if (Input::GetKeyDown(Key::Digit6) && gearRef.id && !Destruction::IsFractured(gearRef.id)) {
            if (const auto gear = gameObject.GetTransform().FindTransform(gearRef)) {
                const Vector3 hit = gear->GetPosition() + Vector3(0.0f, 0.94f, 0.34f);
                Destruction::ApplyImpact(gearRef.id, hit, Vector3(0, 60, -80), 1.65f);
                ++gearHits;
                Debug::DrawSphere(hit, 0.22f, {1, 0.55f, 0.08f, 1}, 0.25f, true, 16);
                g_lastDestructionEvent = "Steel gear hit " + std::to_string(gearHits);
                Debug::Log(g_lastDestructionEvent.c_str());
            }
        }

        // F: Instant freeze / resume for TimeChannels::Effects (stasis impulse accumulation).
        if (Input::GetKeyDown(Key::F)) {
            const float current = Time::GetChannelScale(TimeChannels::Effects);
            if (current > 0.02f) {
                effectsPresetIndex = 2; // 0.0x (FROZEN)
                Time::SetChannelScale(TimeChannels::Effects, 0.0f);
            } else {
                effectsPresetIndex = 0; // 1.0x
                Time::SetChannelScale(TimeChannels::Effects, 1.0f);
            }
        }

        // G: Cycle Effects speed preset (1.0x -> 0.2x -> 0.0x -> 2.0x).
        if (Input::GetKeyDown(Key::G)) {
            static constexpr float kPresets[] = {1.0f, 0.20f, 0.0f, 2.0f};
            effectsPresetIndex = (effectsPresetIndex + 1) % 4;
            Time::SetChannelScale(TimeChannels::Effects, kPresets[effectsPresetIndex]);
        }

        // T: Cycle Enemies stack speed preset (1.0x -> 0.25x -> 0.0x -> 2.0x).
        if (Input::GetKeyDown(Key::T)) {
            static constexpr float kPresets[] = {1.0f, 0.25f, 0.0f, 2.0f};
            enemiesPresetIndex = (enemiesPresetIndex + 1) % 4;
            Time::SetChannelScale(TimeChannels::Enemies, kPresets[enemiesPresetIndex]);
        }

        // Optional gentle camera glide (WASD + Q/E, Shift boost) without locking mouse cursor.
        UpdateCamera(uiDt);

        hudTimer += uiDt;
        if (hudTimer >= 0.08f) {
            hudTimer = 0.0f;
            RefreshHud();
        }
    }

private:
    void UpdateCamera(float dt) {
        auto camOpt = gameObject.GetTransform().FindTransform(mainCameraRef);
        if (!camOpt) {
            return;
        }
        Vector3 move(0.0f, 0.0f, 0.0f);
        if (Input::GetKey(Key::D) || Input::GetKey(Key::Right)) move.x += 1.0f;
        if (Input::GetKey(Key::A) || Input::GetKey(Key::Left))  move.x -= 1.0f;
        if (Input::GetKey(Key::W) || Input::GetKey(Key::Up))    move.z -= 1.0f;
        if (Input::GetKey(Key::S) || Input::GetKey(Key::Down))  move.z += 1.0f;
        if (Input::GetKey(Key::E)) move.y += 1.0f;
        if (Input::GetKey(Key::Q)) move.y -= 1.0f;

        if (move.Magnitude() > 0.001f) {
            const float boost = (Input::GetKey(Key::LeftShift) || Input::GetKey(Key::RightShift)) ? 2.2f : 1.0f;
            const Vector3 delta = move.Normalized() * (camSpeed * boost * dt);
            camOpt->SetLocalPosition(camOpt->GetLocalPosition() + delta);
        }
    }

    void RefreshHud() {
        if (statusTextRef.id == 0) {
            return;
        }
        const float fxScale = Time::GetChannelScale(TimeChannels::Effects);
        const float enScale = Time::GetChannelScale(TimeChannels::Enemies);
        const std::size_t debris = Destruction::ActiveDebrisCount();
        char buf[512];
        std::snprintf(
            buf,
            sizeof(buf),
            "ZEAL   /   DESTRUCTION LAB\n"
            "[6] Steel gear   /   %s\n"
            "[F] Freeze or resume the shards\n\n"
            "[1] Wall    [2] Pillar    [3] Ice block\n"
            "[4] Striker    [5] Explosion\n"
            "[G] Effects speed    [T] Enemy speed\n"
            "[WASD / QE] Move camera\n"
            "-------------------------------------\n"
            "Effects: %.2fx%s | Enemies: %.2fx%s\n"
            "Debris: %zu | Detached: %d\n"
            "%s",
            Destruction::IsFractured(gearRef.id) ? "Fractured" :
                (gearHits == 0 ? "0 / 3 hits" : gearHits == 1 ? "1 / 3 hits" : gearHits == 2 ? "2 / 3 hits" : "Check console"),
            fxScale, (fxScale <= 0.02f ? " (FROZEN)" : ""),
            enScale, (enScale <= 0.02f ? " (FROZEN)" : ""),
            debris,
            g_totalDetachedEvents,
            g_lastDestructionEvent.c_str());
        GameUI::SetText(statusTextRef.id, buf);
    }

    GameObjectReference mainCameraRef{};
    GameObjectReference wallRef{};
    GameObjectReference gearRef{};
    int gearHits = 0;
    GameObjectReference pillarRef{};
    GameObjectReference frozenBlockRef{};
    GameObjectReference strikerRef{};
    GameObjectReference statusTextRef{};
    float camSpeed = 8.0f;
    float hudTimer = 0.0f;
    int effectsPresetIndex = 0;
    int enemiesPresetIndex = 1;
};

const bool regListener = RegisterScript<Temp_v1_2_DestructionListener>("Temp_v1_2_DestructionListener");
const bool regController = RegisterScript<Temp_v1_2_ShowcaseController>("Temp_v1_2_ShowcaseController");

} // namespace
