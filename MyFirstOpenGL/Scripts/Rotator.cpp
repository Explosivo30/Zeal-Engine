#include "../Component.h"

class Rotator : public Component {
public:
    using Component::Component;

    void Update(float deltaTime) override {
        transform.Rotate(0.f, 90.f * deltaTime, 0.f);
    }
};

static const bool registered = RegisterScript<Rotator>("Rotator");
