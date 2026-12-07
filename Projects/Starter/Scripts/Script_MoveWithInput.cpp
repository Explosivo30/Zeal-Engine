#include "Component.h"

namespace {
class MoveWithInput : public Component {
public:
    using Component::Component;

    void SerializeFields(FieldVisual& fields) override {
        fields.Float("speed", "Move Speed", speed);
    }

    void Update(float deltaTime) override {
        const Vector2 digital(
            static_cast<float>(Input::GetAction({Key::D, Key::Right, GamepadButton::DpadRight})) -
            static_cast<float>(Input::GetAction({Key::A, Key::Left, GamepadButton::DpadLeft})),
            static_cast<float>(Input::GetAction({Key::W, Key::Up, GamepadButton::DpadUp})) -
            static_cast<float>(Input::GetAction({Key::S, Key::Down, GamepadButton::DpadDown})));

        const Vector2 stick = Input::GetStick(GamepadStick::Left);
        const Vector2 movement = digital != Vector2{} ? digital.Normalized() : stick;

        if (Input::GetActionDown({Key::Space, MouseButton::Left, GamepadButton::South})) {
            direction = -direction;
        }

        const Vector3 velocity(movement.x, 0.f, -movement.y);
        transform.SetLocalPosition(transform.GetLocalPosition() + velocity * (speed * direction * deltaTime));
    }

private:
    float speed = 4.f;
    float direction = 1.f;
};

const bool registered = RegisterScript<MoveWithInput>("MoveWithInput");
}
