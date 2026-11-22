#pragma once
#include "Assets.h"
#include "Scene.h"
#include <memory>
#include <unordered_map>
class CharacterLibrary {
public:
    CharacterLibrary();~CharacterLibrary();
    void Draw(const GameObject& object,AssetManager& assets,GLuint program);
    void Validate(AssetManager& assets);
private:
    struct Asset;std::unordered_map<std::string,std::unique_ptr<Asset>> cache;
    GLuint buffer=0,texture=0;
    Asset& Load(const std::string& key,AssetManager& assets);
};
void AnimateCharacter(CharacterComponent& character,const std::string& clip,float dt,float speed=1.f);
