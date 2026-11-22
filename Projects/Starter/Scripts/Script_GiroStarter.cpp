#include "Component.h"

namespace {
class Script_GiroStarter : public Component {
public:
    using Component::Component;

    void Start() override {
    }

    void Update(float deltaTime) override {
    }
};

const bool registered = RegisterScript<Script_GiroStarter>("GiroStarter");
}
