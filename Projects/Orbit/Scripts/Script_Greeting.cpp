#include "Component.h"
#include "Animation.h"
namespace
{
class Script_Greeting final : public Component
{
  public:
    using Component::Component;
    void Update(float deltaTime) override
    {
        remaining -= deltaTime;
        if (remaining > 0)
            return;
        Animator::SetTrigger(gameObject.Id(), "Wave");
        Animator::SetTrigger(gameObject.Id(), "Happy");
        remaining = repeatSeconds;
    }

  private:
    static constexpr float repeatSeconds = 4.f;
    float remaining = 0.25f;
};
const bool registered = RegisterScript<Script_Greeting>("Greeting");
} // namespace
