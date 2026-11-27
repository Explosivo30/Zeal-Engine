#include "Component.h"

namespace {
class Script_GiroStarter : public Component {
public:
    using Component::Component;

    void SerializeFields(FieldVisual& fields) override {
        fields.Float("degreesPerSecond", "Rotation Speed (deg/s)", degreesPerSecond);
    }

    void Update(float deltaTime) override {
        transform.Rotate(0.f, degreesPerSecond * deltaTime, 0.f);
    }

private:
    float degreesPerSecond = 90.f;
};

const bool registered = RegisterScript<Script_GiroStarter>("GiroStarter");
}
