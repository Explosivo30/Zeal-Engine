# Lifecycle & Execution Order

`ScriptRunner` (`EngineRuntimeZeal/ScriptRunner.h`) manages the deterministic execution order of every attached `Component` during Play Mode and inside `ZealPlayer`.

![Zeal-Engine Component Lifecycle and Frame Execution Order](assets/diagrams/lifecycle.svg)

## Initialization Phase

When Play Mode begins or a `GameObject` is instantiated at runtime (`gameObject.Instantiate()` or `InstantiateClone()`):

1. **Construction & Field Application**: The `ScriptFactory` constructs the `Component` with its owning `ScriptGameObject`, and `ScriptFieldApplier` populates values declared in `SerializeFields()`.
2. **`Awake()`**: Called once per component immediately upon registration, before `Start()`. Use `Awake()` for internal initialization that does not depend on other components having run `Start()`.
3. **`OnEnable()`**: Called whenever the component is enabled and its owning `GameObject` is active in the hierarchy (`IsActiveInHierarchy()`). Re-triggered if the object or component is disabled and later re-enabled.
4. **`Start()`**: Called once before the component's first `Update()`, only if the component is active and enabled. Safe for cross-object lookups (`Find`, `FindWithTag`, `FindTransform`).

## Per-Frame Simulation Order

Each frame executes subsystems in a consistent sequence:

1. **Time & Input**: `Time::BeginFrame(rawDelta)` updates global and per-channel `TimeChannels` deltas; input state is polled for keyboard, mouse, and gamepads.
2. **Fixed Step Loop (`FixedUpdate` + Physics)**:
   - `ScriptRunner` accumulates elapsed time against `Time::FixedDeltaTime()` and executes `FixedUpdate(fixedDt)` on active components.
   - `PhysicsWorld::Step()` flushes queued physics commands (`AddForce`, `AddImpulse`, `SetVelocity`, `MovePosition`), steps JoltPhysics, syncs dynamic transforms back to `Scene`, and dispatches physics callbacks:
     - `OnCollisionEnter(ScriptGameObject other)`
     - `OnCollisionStay(ScriptGameObject other)`
     - `OnCollisionExit(ScriptGameObject other)`
     - `OnTriggerEnter(ScriptGameObject other)`
     - `OnTriggerStay(ScriptGameObject other)`
     - `OnTriggerExit(ScriptGameObject other)`
   - Inside any collision or trigger callback, call `Physics::GetCurrentCollision(contact)` to read contact point, normal, penetration depth, impulse, and relative velocity.
3. **Simulation Worlds**:
   - `DestructionWorld::Step()` executes queued atomic fracture swaps, Support Graph BFS detachment, and debris budget cleanup.
   - `ClothWorld::Step()` integrates multithreaded PBD cloth constraints, scene collisions, and topological tears.
   - `NavMeshWorld::UpdateAgents()` steps DetourCrowd steering using each agent's `timeChannel`.
   - `Animator::StepScene()` advances skeletal poses, computes GPU skinning matrices, and dispatches `AnimationEvent` callbacks.
4. **Gameplay Update (`Update`)**:
   - `Component::Update(deltaTime)` runs for every active, enabled component.
   - Each object's `deltaTime` respects its `timeChannel` and `timeScale` (`gameObject.DeltaTime()` / `Time::DeltaTimeFor(channel, objectScale)`).
5. **Post-Update (`LateUpdate`)**:
   - `Component::LateUpdate(deltaTime)` runs after all `Update()` calls finish—ideal for camera follow rigs or reading finalized bone sockets (`Animator::GetBoneWorldMatrix`).
6. **UI, Audio & Rendering**:
   - `UISystem::Update()` resolves layout and pointer/keyboard navigation.
   - `AudioEngine::SyncScene()` updates listener pose, 3D voices, raycast occlusion, and bus ducking.
   - The OpenGL 4.6 renderer renders the scene, post-processing, debug lines (`Debug::TickDraw`), and GameUI.
7. **Scene Transition Boundary**:
   - `SceneManager::Pump()` finalizes completed async scene loads at a safe frame boundary.

## Extensible System Events (`OnEvent`)

Subsystems communicate specialized events to scripts without breaking the `Component` vtable by calling `Component::OnEvent(const char* eventName, const void* payload)`:

| Event Name | Payload Type | Triggered By |
| --- | --- | --- |
| Custom clip event name (e.g. `"Footstep"`) | `const AnimationEventPayload*` | `Animator::StepScene()` crossing an `AnimatorClipEvent` timestamp |
| `"Destruction.Fractured"` | `const DestructionFractureEvent*` | `DestructionWorld` when a `DestructibleComponent` fractures |
| `"Destruction.ChunkDetached"` | `const DestructionChunkDetachedEvent*` | `DestructionWorld` when a chunk loses support and detaches |
| `"Cloth.Torn"` | `const ClothTearEvent*` | `ClothWorld` when a cloth constraint tears |

```cpp
void OnEvent(const char* eventName, const void* payload) override {
    if (std::strcmp(eventName, "Footstep") == 0 && payload) {
        const auto* ev = static_cast<const AnimationEventPayload*>(payload);
        Audio::PlayCueAsset("Audio/Footsteps.zealcue", transform.GetPosition(), 1.0f);
    }
}
```

## Shutdown & Destruction

- **`OnDisable()`**: Invoked when a component is disabled (`SetEnabled(false)`), its `GameObject` is deactivated (`SetActive(false)`), or before destruction.
- **`OnDestroy()`**: Invoked when `gameObject.Destroy()` removes the object or when Play Mode stops (`ScriptRunner::Clear()`).
