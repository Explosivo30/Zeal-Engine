# Ciclo de Vida y Orden de Ejecución

`ScriptRunner` (`EngineRuntimeZeal/ScriptRunner.h`) gestiona el orden determinista de ejecución de cada `Component` adjunto durante el modo Play y dentro de `ZealPlayer`.

![Ciclo de vida de Component y orden de ejecución por frame en Zeal-Engine](assets/diagrams/lifecycle.svg)

## Fase de Inicialización

Al iniciar Play o instanciar un `GameObject` en ejecución (`gameObject.Instantiate()` o `InstantiateClone()`):

1. **Construcción y Carga de Campos**: `ScriptFactory` instancia el `Component` con su `ScriptGameObject` propietario, y `ScriptFieldApplier` inyecta los valores serializados declarados en `SerializeFields()`.
2. **`Awake()`**: Se ejecuta una vez por componente inmediatamente tras registrarse, antes de `Start()`. Úsalo para inicialización interna que no dependa de otros componentes.
3. **`OnEnable()`**: Se invoca siempre que el componente esté habilitado y su `GameObject` esté activo en la jerarquía (`IsActiveInHierarchy()`). Vuelve a ejecutarse si se desactiva y reactiva después.
4. **`Start()`**: Se invoca una sola vez antes del primer `Update()`, solo si el componente está activo y habilitado. Es el lugar seguro para búsquedas entre objetos (`Find`, `FindWithTag`, `FindTransform`).

## Orden de Simulación por Frame

Cada frame ejecuta los subsistemas en una secuencia fija:

1. **Tiempo e Input**: `Time::BeginFrame(rawDelta)` actualiza los deltas globales y de cada canal en `TimeChannels`; se muestrea el estado de teclado, ratón y mando.
2. **Paso Fijo (`FixedUpdate` + Física)**:
   - `ScriptRunner` acumula el tiempo frente a `Time::FixedDeltaTime()` y ejecuta `FixedUpdate(fixedDt)` en los componentes activos.
   - `PhysicsWorld::Step()` vacía la cola segura de comandos (`AddForce`, `AddImpulse`, `SetVelocity`, `MovePosition`), avanza JoltPhysics, sincroniza transformaciones dinámicas a `Scene` y despacha los callbacks de colisión:
     - `OnCollisionEnter(ScriptGameObject other)`
     - `OnCollisionStay(ScriptGameObject other)`
     - `OnCollisionExit(ScriptGameObject other)`
     - `OnTriggerEnter(ScriptGameObject other)`
     - `OnTriggerStay(ScriptGameObject other)`
     - `OnTriggerExit(ScriptGameObject other)`
   - Dentro de cualquiera de estos callbacks, llama a `Physics::GetCurrentCollision(contact)` para obtener punto de contacto, normal, penetración, impulso y velocidad relativa.
3. **Mundos de Simulación**:
   - `DestructionWorld::Step()` ejecuta fracturas atómicas en cola, recorridos BFS del Support Graph y limpieza del límite de escombros.
   - `ClothWorld::Step()` integra telas PBD en paralelo, colisiones con la escena y rasgaduras topológicas.
   - `NavMeshWorld::UpdateAgents()` avanza el steering de DetourCrowd respetando el `timeChannel` de cada agente.
   - `Animator::StepScene()` actualiza poses esqueléticas, matrices de skinning GPU y dispara los `AnimationEvent`.
4. **Actualización de Lógica (`Update`)**:
   - `Component::Update(deltaTime)` corre en cada componente activo y habilitado.
   - El `deltaTime` recibido respeta el `timeChannel` y `timeScale` del objeto (`gameObject.DeltaTime()` / `Time::DeltaTimeFor()`).
5. **Post-Actualización (`LateUpdate`)**:
   - `Component::LateUpdate(deltaTime)` corre tras completar todos los `Update()`—ideal para cámaras de seguimiento o lectura de sockets de huesos (`Animator::GetBoneWorldMatrix`).
6. **UI, Audio y Render**:
   - `UISystem::Update()` calcula layouts y procesa ratón/teclado/mando.
   - `AudioEngine::SyncScene()` actualiza el listener, voces 3D, oclusión por raycast y ducking entre buses.
   - El renderer OpenGL 4.6 dibuja la escena, post-procesado, líneas de debug (`Debug::TickDraw`) y GameUI.
7. **Frontera de Cambio de Escena**:
   - `SceneManager::Pump()` aplica las cargas asíncronas completadas en un punto seguro del frame.

## Eventos Extensibles (`OnEvent`)

Los subsistemas envían eventos especializados sin romper la vtable de `Component` invocando `Component::OnEvent(const char* eventName, const void* payload)`:

| Nombre de Evento | Tipo de `payload` | Origen |
| --- | --- | --- |
| Nombre personalizado del clip (ej. `"Footstep"`) | `const AnimationEventPayload*` | `Animator::StepScene()` al cruzar un `AnimatorClipEvent` |
| `"Destruction.Fractured"` | `const DestructionFractureEvent*` | `DestructionWorld` cuando un `DestructibleComponent` se fractura |
| `"Destruction.ChunkDetached"` | `const DestructionChunkDetachedEvent*` | `DestructionWorld` cuando un fragmento pierde soporte y se desprende |
| `"Cloth.Torn"` | `const ClothTearEvent*` | `ClothWorld` al romperse una restricción de tela |

```cpp
void OnEvent(const char* eventName, const void* payload) override {
    if (std::strcmp(eventName, "Footstep") == 0 && payload) {
        const auto* ev = static_cast<const AnimationEventPayload*>(payload);
        Audio::PlayCueAsset("Audio/Footsteps.zealcue", transform.GetPosition(), 1.0f);
    }
}
```

## Desactivación y Destrucción

- **`OnDisable()`**: Se llama al deshabilitar un componente (`SetEnabled(false)`), desactivar su `GameObject` (`SetActive(false)`) o justo antes de destruirse.
- **`OnDestroy()`**: Se llama al eliminar el objeto con `gameObject.Destroy()` o al detener el modo Play (`ScriptRunner::Clear()`).
