#include "../Component.h"

namespace {
class Script_Interruptor : public Component {
public:
    using Component::Component;

    void SerializeFields(FieldVisual& fields) override {
        fields.Object("door", "Puerta", puerta);
    }

    void Start() override {
        std::optional<ScriptTransform> destino = transform.FindTransform(puerta);
        if (!destino.has_value()) return;

        Vector3 posicion = destino->GetLocalPosition();
        posicion.y += 2.0f;
        destino->SetLocalPosition(posicion);
    }

private:
    GameObjectReference puerta;
};

const bool registered = RegisterScript<Script_Interruptor>("Interruptor");
}
