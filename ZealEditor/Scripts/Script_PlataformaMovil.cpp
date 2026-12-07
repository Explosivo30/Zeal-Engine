#include "../Component.h"
#include <cmath>
namespace {
class Script_PlataformaMovil : public Component {
public:
    using Component::Component;

    Vector3 init;
    float time = 0.0f;
    float height = 5.0f;
    Vector3 direction{ 0.0f, 1.0f, 0.0f };

    virtual void SerializeFields(FieldVisual& fields) override 
    {
        fields.Float("height", "Distancia", height);
        fields.Vector("direction", "Direccion", direction);
    }

    void Start() override {
        init = transform.GetLocalPosition();
    }

    void Update(float deltaTime) override {
        time += deltaTime;
        const Vector3 finalDestiny = init + direction.Normalized() * height;

        const float recorrido = (1.0f - std::cos(time * 2.0f)) * 0.5f;
        transform.SetLocalPosition(Vector3::Lerp(init, finalDestiny, recorrido));

    }
};

const bool registered = RegisterScript<Script_PlataformaMovil>("PlataformaMovil");
}
