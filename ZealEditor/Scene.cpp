#include "Scene.h"
#include <json.hpp>
#include <gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include "../EngineRuntimeZeal/EngineAPI.h"
#include "../EngineRuntimeZeal/Platform.h"

using Json=nlohmann::json;
namespace {
Json Vec(const glm::vec3& v){return Json::array({v.x,v.y,v.z});}
glm::vec3 ReadVec(const Json& j) {
    if(!j.is_array()||j.size()!=3)throw std::runtime_error("Invalid vector.");
    glm::vec3 v(j.at(0).get<float>(),j.at(1).get<float>(),j.at(2).get<float>());
    for(int i=0;i<3;++i)if(!std::isfinite(v[i]))throw std::runtime_error("Value must be finite.");
    return v;
}
float Number(const Json& j,const char* key,float fallback,float minimum,float maximum) {
    const float value=j.value(key,fallback);
    if(!std::isfinite(value)||value<minimum||value>maximum)
        throw std::runtime_error(std::string("Value out of range: ")+key);
    return value;
}
uint32_t Id(const Json& j,const char* key) {
    if(!j.contains(key))return 0;
    const auto& value=j.at(key);
    if(!value.is_number_integer()||(!value.is_number_unsigned()&&value.get<int64_t>()<0))
        throw std::runtime_error("Invalid ID.");
    const auto id=value.get<uint64_t>();
    if(id>=std::numeric_limits<uint32_t>::max())throw std::runtime_error("ID out of range.");
    return static_cast<uint32_t>(id);
}
Json Encode(const GameObject& o) {
    Json data={{"id",o.id},{"parent",o.parent},{"name",o.name},{"tag",o.tag},{"mesh",o.mesh},{"texture",o.texture},
        {"visible",o.visible},{"meshVisible",o.meshVisible},{"doubleSided",o.doubleSided},{"alphaCutoff",o.alphaCutoff},
        {"emission",o.emission},{"color",{o.color.r,o.color.g,o.color.b,o.color.a}},
        {"transform",{{"position",Vec(o.transform.position)},{"rotation",Vec(o.transform.rotation)},{"scale",Vec(o.transform.scale)}}}};
    if(!o.scripts.empty())data["scripts"]=o.scripts;

    if (!o.scriptFloats.empty()){data["scriptFloats"] = o.scriptFloats;}

    if (!o.scriptObjects.empty()) {
        data["scriptObjects"] = o.scriptObjects;
    }

    if(o.light) {
        const auto& l=*o.light;
        const char* type=l.type==LightType::Directional?"directional":l.type==LightType::Spot?"spot":"point";
        data["light"]={{"type",type},{"color",Vec(l.color)},{"intensity",l.intensity},{"range",l.range},
            {"innerAngle",l.innerAngle},{"outerAngle",l.outerAngle},{"enabled",l.enabled},{"followCamera",l.followCamera}};
    }
    if(o.camera) {
        const auto& c=*o.camera;
        data["camera"]={{"enabled",c.enabled},{"main",c.main},{"fov",c.fov},{"near",c.nearPlane},
            {"far",c.farPlane},{"moveSpeed",c.moveSpeed}};
    }
    if(o.collider) {
        const auto& c=*o.collider;
        data["collider"]={{"type",c.type==ColliderType::Box?"box":"mesh"},{"enabled",c.enabled},
            {"useMeshBounds",c.useMeshBounds},{"center",Vec(c.center)},{"size",Vec(c.size)}};
    }
    if(o.player) {
        const auto& p=*o.player;
        data["player"]={{"enabled",p.enabled},{"radius",p.radius},{"height",p.height},
            {"crouchHeight",p.crouchHeight},{"eyeHeight",p.eyeHeight},{"crouchEyeHeight",p.crouchEyeHeight},
            {"speed",p.speed},{"walkSpeed",p.walkSpeed},{"crouchSpeed",p.crouchSpeed},
            {"groundAcceleration",p.groundAcceleration},{"airAcceleration",p.airAcceleration},
            {"airSpeedCap",p.airSpeedCap},{"friction",p.friction},{"stopSpeed",p.stopSpeed},
            {"gravity",p.gravity},{"jumpSpeed",p.jumpSpeed},{"stepHeight",p.stepHeight},
            {"maxSlope",p.maxSlope},{"sensitivity",p.sensitivity}};
    }
    return data;
}
GameObject Decode(const Json& j) {
    GameObject o;o.id=Id(j,"id");o.parent=Id(j,"parent");
    if(j.contains("scripts"))o.scripts=j.at("scripts").get<std::vector<std::string>>();

    if (j.contains("scriptFloats")) {
        j.at("scriptFloats").get_to(o.scriptFloats);
    }

    if (j.contains("scriptObjects")) {
        j.at("scriptObjects").get_to(o.scriptObjects);
    }

    o.name=j.at("name").get<std::string>();o.tag=j.value("tag",std::string());
    o.mesh=j.value("mesh",std::string("builtin:cube"));o.texture=j.value("texture",std::string());
    o.visible=j.value("visible",true);
    o.meshVisible=j.value("meshVisible",true);
    o.doubleSided=j.value("doubleSided",true);
    o.alphaCutoff=Number(j,"alphaCutoff",0.f,0.f,1.f);
    o.emission=Number(j,"emission",0.f,0.f,100.f);
    if(o.name.size()>127||o.tag.size()>127||o.mesh.size()>1024||o.texture.size()>1024)
        throw std::runtime_error("Name or path is too long.");
    const auto& t=j.at("transform");
    o.transform.position=ReadVec(t.at("position"));o.transform.rotation=ReadVec(t.at("rotation"));
    o.transform.scale=ReadVec(t.at("scale"));
    for(int i=0;i<3;++i)if(o.transform.scale[i]<MinimumScale||o.transform.scale[i]>10000.f)
        throw std::runtime_error("Scale is outside the allowed range.");
    const auto color=j.value("color",Json::array({1.f,1.f,1.f,1.f}));
    if(!color.is_array()||color.size()!=4)throw std::runtime_error("Invalid color.");
    for(int i=0;i<4;++i) {
        o.color[i]=color.at(i).get<float>();
        if(!std::isfinite(o.color[i]))throw std::runtime_error("Color values must be finite.");
        o.color[i]=std::clamp(o.color[i],0.f,1.f);
    }
    if(j.contains("light")) {
        const auto& data=j.at("light");LightComponent light;
        const auto type=data.value("type",std::string("directional"));
        if(type=="point")light.type=LightType::Point;else if(type=="spot")light.type=LightType::Spot;
        else if(type!="directional")throw std::runtime_error("Unknown light type.");
        if(data.contains("color"))light.color=ReadVec(data.at("color"));
        for(int i=0;i<3;++i)if(light.color[i]<0||light.color[i]>1)throw std::runtime_error("Invalid light color.");
        light.intensity=Number(data,"intensity",1.f,0.f,1000.f);
        light.range=Number(data,"range",15.f,.01f,100000.f);
        light.innerAngle=Number(data,"innerAngle",10.f,.1f,89.8f);
        light.outerAngle=Number(data,"outerAngle",15.f,light.innerAngle,89.9f);
        light.enabled=data.value("enabled",true);light.followCamera=data.value("followCamera",false);
        o.light=light;
    }
    if(j.contains("camera")) {
        const auto& data=j.at("camera");CameraComponent camera;
        camera.enabled=data.value("enabled",true);camera.main=data.value("main",true);
        camera.fov=Number(data,"fov",60.f,10.f,120.f);
        camera.nearPlane=Number(data,"near",.1f,.00001f,1000.f);
        camera.farPlane=Number(data,"far",100.f,camera.nearPlane+.00001f,100000.f);
        camera.moveSpeed=Number(data,"moveSpeed",3.f,.01f,1000.f);
        o.camera=camera;
    }
    if(j.contains("collider")) {
        const auto& d=j.at("collider");ColliderComponent c;
        const auto type=d.value("type",std::string("box"));
        if(type=="mesh")c.type=ColliderType::Mesh;
        else if(type!="box")throw std::runtime_error("Unknown collider type.");
        c.enabled=d.value("enabled",true);c.useMeshBounds=d.value("useMeshBounds",true);
        if(d.contains("center"))c.center=ReadVec(d.at("center"));
        if(d.contains("size"))c.size=ReadVec(d.at("size"));
        for(int i=0;i<3;++i)if(c.size[i]<.001f||c.size[i]>10000.f)throw std::runtime_error("Invalid collider size.");
        o.collider=c;
    }
    if(j.contains("player")) {
        const auto& d=j.at("player");PlayerComponent p;p.enabled=d.value("enabled",true);
        p.radius=Number(d,"radius",p.radius,.1f,1.f);
        p.height=Number(d,"height",p.height,2*p.radius+.02f,4.f);
        p.crouchHeight=Number(d,"crouchHeight",p.crouchHeight,2*p.radius+.02f,p.height);
        p.eyeHeight=Number(d,"eyeHeight",p.eyeHeight,.1f,p.height);
        p.crouchEyeHeight=Number(d,"crouchEyeHeight",p.crouchEyeHeight,.1f,p.crouchHeight);
        p.speed=Number(d,"speed",p.speed,.1f,30.f);p.walkSpeed=Number(d,"walkSpeed",p.walkSpeed,.1f,p.speed);
        p.crouchSpeed=Number(d,"crouchSpeed",p.crouchSpeed,.1f,p.speed);
        p.groundAcceleration=Number(d,"groundAcceleration",p.groundAcceleration,.1f,100.f);
        p.airAcceleration=Number(d,"airAcceleration",p.airAcceleration,0.f,100.f);
        p.airSpeedCap=Number(d,"airSpeedCap",p.airSpeedCap,0.f,30.f);
        p.friction=Number(d,"friction",p.friction,0.f,30.f);p.stopSpeed=Number(d,"stopSpeed",p.stopSpeed,0.f,10.f);
        p.gravity=Number(d,"gravity",p.gravity,1.f,60.f);p.jumpSpeed=Number(d,"jumpSpeed",p.jumpSpeed,0.f,20.f);
        p.stepHeight=Number(d,"stepHeight",p.stepHeight,0.f,.7f);p.maxSlope=Number(d,"maxSlope",p.maxSlope,0.f,80.f);
        p.sensitivity=Number(d,"sensitivity",p.sensitivity,.01f,2.f);o.player=p;
    }
    return o;
}
Json Read(const std::filesystem::path& path,const char* type,const char* legacyType=nullptr) {
    std::ifstream in(path);if(!in)throw std::runtime_error("Could not open: "+path.string());
    const auto data=Json::parse(in);
    const auto format=data.value("format",std::string{});
    const bool validType=(format==type)||(legacyType&&format==legacyType);
    if(!validType||data.at("version")!=1)throw std::runtime_error("Unsupported format.");
    return data;
}
void Write(const std::filesystem::path& path,const Json& data) {
    Zeal::Platform::WriteFileAtomic(path, data.dump(2) + "\n");
}
}


glm::vec3 DirectionToRotation(const glm::vec3& direction) {
    if(glm::length(direction)<.00001f)return glm::vec3(0);
    const auto d=glm::normalize(direction);
    const float pitch=std::asin(std::clamp(d.y,-1.f,1.f));
    const float yaw=std::abs(std::cos(pitch))<.0001f?0.f:std::atan2(-d.x,-d.z);
    return glm::degrees(glm::vec3(pitch,yaw,0));
}
namespace {
constexpr uint32_t kIdLocalMask = 0x000FFFFFu; // 20 bits (~1M objects per peer namespace)
constexpr uint32_t kIdNamespaceShift = 20u;
constexpr uint32_t kMaxIdNamespace = 0x0FFEu;  // 4094 distinct collab peer namespaces
}

void Scene::SetIdNamespace(uint32_t peerNamespace) {
    idNamespace = peerNamespace <= kMaxIdNamespace ? peerNamespace : (peerNamespace % kMaxIdNamespace) + 1u;
    nextScopedCounter = 1;
    if (idNamespace != 0) {
        for (const auto& o : objects) {
            if ((o.id >> kIdNamespaceShift) == idNamespace) {
                const uint32_t local = o.id & kIdLocalMask;
                if (local >= nextScopedCounter && local < kIdLocalMask) {
                    nextScopedCounter = local + 1;
                }
            }
        }
    }
}

uint32_t Scene::Add(GameObject object) {
    if(objects.size()>=10000)throw std::runtime_error("Object limit reached.");
    if(object.parent&&!Find(object.parent))throw std::runtime_error("Parent object not found.");
    uint32_t allocatedId = 0;
    if (idNamespace == 0) {
        while (nextId == 0 || Find(nextId) != nullptr) {
            if (nextId >= kIdLocalMask) throw std::runtime_error("Object ID limit reached.");
            ++nextId;
        }
        allocatedId = nextId++;
    } else {
        while (nextScopedCounter < kIdLocalMask) {
            const uint32_t candidate = (idNamespace << kIdNamespaceShift) | nextScopedCounter++;
            if (candidate != 0 && Find(candidate) == nullptr) {
                allocatedId = candidate;
                break;
            }
        }
        if (allocatedId == 0) throw std::runtime_error("Object ID limit reached for this peer.");
    }
    object.id=allocatedId;if(object.name.empty())object.name="Object";
    objects.push_back(std::move(object));return objects.back().id;
}
bool Scene::Upsert(GameObject object) {
    if (object.id == 0 || object.id == std::numeric_limits<uint32_t>::max()) return false;
    if (object.parent && object.parent == object.id) return false;
    if (object.parent) {
        const GameObject* ancestor = Find(object.parent);
        if (!ancestor) return false;
        int depth = 0;
        while (ancestor) {
            if (ancestor->id == object.id || ++depth >= 128) return false;
            ancestor = Find(ancestor->parent);
        }
    }
    if (object.name.empty()) object.name = "Object";
    if (GameObject* existing = Find(object.id)) {
        *existing = std::move(object);
        return true;
    }
    if (objects.size() >= 10000) return false;
    const uint32_t ns = object.id >> kIdNamespaceShift;
    const uint32_t local = object.id & kIdLocalMask;
    if (ns == 0 && local < kIdLocalMask) {
        nextId = std::max(nextId, local + 1);
    } else if (idNamespace != 0 && ns == idNamespace && local < kIdLocalMask) {
        nextScopedCounter = std::max(nextScopedCounter, local + 1);
    }
    objects.push_back(std::move(object));
    return true;
}
GameObject* Scene::Find(uint32_t id){for(auto& o:objects)if(o.id==id)return &o;return nullptr;}
const GameObject* Scene::Find(uint32_t id)const{for(const auto& o:objects)if(o.id==id)return &o;return nullptr;}
glm::mat4 Scene::WorldMatrix(uint32_t id) const {
    glm::mat4 result(1.f);const auto* object=Find(id);int depth=0;
    while(object) {
        if(++depth>128)throw std::runtime_error("Hierarchy contains a cycle or is nested too deeply.");
        result=object->transform.Matrix()*result;
        if(!object->parent)break;
        object=Find(object->parent);
        if(!object)throw std::runtime_error("Parent reference does not exist.");
    }
    return result;
}
bool Scene::IsVisible(uint32_t id) const {
    const auto* object=Find(id);int depth=0;
    while(object) {
        if(++depth>128)return false;
        if(!object->visible)return false;
        if(!object->parent)return true;
        object=Find(object->parent);
    }
    return false;
}

std::optional<Transform> Scene::LocalTransformFromWorld(const GameObject& object, const glm::mat4& world) const
{
    if (object.parent == 0)
    {
        return Transform::FromMatrix(world);
    }
    const glm::mat4 parentWorld = WorldMatrix(object.parent);
    const glm::mat4 local = glm::inverse(parentWorld) * world;

    return Transform::FromMatrix(local);
}

bool Scene::SetWorldMatrix(uint32_t id,const glm::mat4& world) {
    GameObject* object=Find(id);

    if(!object)return false;

    const std::optional<Transform> transform = LocalTransformFromWorld(*object, world);

    if (!transform) return false;

    SetLocalPosition(object->transform, transform->position);
    SetLocalRotation(object->transform, transform->rotation);
    SetLocalScale(object->transform, transform->scale);
    return true;
}



bool Scene::SetParent(uint32_t id,uint32_t parent) {
    auto* object=Find(id);if(!object||id==parent||parent&&!Find(parent))return false;
    const auto* ancestor=Find(parent);int depth=0;
    while(ancestor) {
        if(ancestor->id==id||++depth>=128)return false;
        ancestor=Find(ancestor->parent);
    }
    const auto world=WorldMatrix(id);
    const auto local=parent?glm::inverse(WorldMatrix(parent))*world:world;
    const auto transform=Transform::FromMatrix(local);if(!transform)return false;
    object->parent=parent;object->transform=*transform;return true;
}

bool Scene::Remove(uint32_t id) {
    if(!Find(id))return false;
    std::unordered_set<uint32_t> removed{id};
    bool changed=true;
    while(changed) {
        changed=false;
        for(const auto& o:objects)if(removed.count(o.parent)&&removed.insert(o.id).second)changed=true;
    }
    objects.erase(std::remove_if(objects.begin(),objects.end(),[&](const auto& o){return removed.count(o.id)>0;}),objects.end());
    for (auto& remaining : objects) {
        for (auto scriptIt = remaining.scriptObjects.begin(); scriptIt != remaining.scriptObjects.end(); ) {
            auto& fields = scriptIt->second;
            for (auto fieldIt = fields.begin(); fieldIt != fields.end(); ) {
                if (removed.count(fieldIt->second)) {
                    fieldIt = fields.erase(fieldIt);
                } else {
                    ++fieldIt;
                }
            }
            if (fields.empty()) {
                scriptIt = remaining.scriptObjects.erase(scriptIt);
            } else {
                ++scriptIt;
            }
        }
    }
    if(removed.count(dayNight.sun)||removed.count(dayNight.moon))dayNight.enabled=false;
    for(auto* reference:{&dayNight.sun,&dayNight.moon,&dayNight.sunVisual,&dayNight.moonVisual})
        if(removed.count(*reference))*reference=0;
    return true;
}

void Scene::ValidateHierarchy() const {
    std::unordered_set<uint32_t> ids;
    for(const auto& object:objects)
        if(!object.id||object.id==std::numeric_limits<uint32_t>::max()||!ids.insert(object.id).second)
            throw std::runtime_error("Duplicate or invalid ID.");
    for(const auto& o:objects){if(o.parent&&!Find(o.parent))throw std::runtime_error("Parent object not found.");WorldMatrix(o.id);}
    if(dayNight.enabled) {
        const auto* sun=Find(dayNight.sun);const auto* moon=Find(dayNight.moon);
        if(!sun||!moon||!sun->light||!moon->light||sun->light->type!=LightType::Directional||
            moon->light->type!=LightType::Directional)throw std::runtime_error("Invalid day/night cycle lights.");
        if(dayNight.sunVisual&&!Find(dayNight.sunVisual)||dayNight.moonVisual&&!Find(dayNight.moonVisual))
            throw std::runtime_error("Day/night cycle model not found.");
    }
}

void Scene::UpdateDayNight(float dt) {
    if(!dayNight.enabled)return;
    if(!std::isfinite(dt)||dt<0||!std::isfinite(dayNight.duration)||dayNight.duration<.1f)return;
    dayNight.angle=static_cast<float>(std::fmod(static_cast<double>(dayNight.angle)+
        360.0/static_cast<double>(dayNight.duration)*dt,360.0));
    if(dayNight.angle<0)dayNight.angle+=360.f;
    const float height=std::cos(glm::radians(dayNight.angle));
    const float daylight=glm::smoothstep(-.16f,.25f,height);
    const float twilight=(1.f-glm::smoothstep(.045f,.4f,std::abs(height)))*
        glm::smoothstep(-.28f,-.065f,height);
    auto orbit=[&](uint32_t lightId,uint32_t visualId,float degrees,float elevation,
                   const glm::vec3& color,float intensity) {
        auto* object=Find(lightId);if(!object||!object->light)return;
        const float radians=glm::radians(degrees);
        const glm::vec3 position(std::sin(radians)*dayNight.radius,std::cos(radians)*dayNight.radius,0);
        Transform world;world.position=position;world.rotation=DirectionToRotation(-position);
        SetWorldMatrix(lightId,world.Matrix());
        object->light->color=color;object->light->intensity=intensity;
        object->light->enabled=elevation>0.f&&intensity>0.00001f;
        if(auto* visual=Find(visualId)) {
            auto matrix=WorldMatrix(visualId);matrix[3]=glm::vec4(position,1);SetWorldMatrix(visualId,matrix);
        }
    };
    const auto sunColor=glm::mix(glm::vec3(1.f,.76f,.52f),glm::vec3(1.f,.98f,.94f),
        glm::smoothstep(.025f,.5f,height));
    const float sunIntensity=glm::smoothstep(0.f,.14f,height)*
        glm::mix(.35f,1.f,glm::smoothstep(0.f,.85f,height));
    const float moonHeight=-height;
    const float moonIntensity=.14f*glm::smoothstep(0.f,.2f,moonHeight)*
        glm::mix(.35f,1.f,glm::smoothstep(0.f,.8f,moonHeight));
    orbit(dayNight.sun,dayNight.sunVisual,dayNight.angle,height,sunColor,sunIntensity);
    orbit(dayNight.moon,dayNight.moonVisual,dayNight.angle+180.f,moonHeight,{.78f,.85f,1.f},moonIntensity);
    lighting.ambientColor=glm::mix(glm::vec3(.65f,.72f,.86f),glm::vec3(.93f,.97f,1.f),daylight);
    lighting.ambientColor=glm::mix(lighting.ambientColor,glm::vec3(1.f,.91f,.79f),twilight*.8f);
    lighting.ambientIntensity=glm::mix(.025f,.18f,daylight)+.07f*twilight;
    lighting.background=glm::mix(glm::vec3(.012f,.018f,.038f),glm::vec3(.42f,.62f,.83f),daylight);
    lighting.background=glm::mix(lighting.background,glm::vec3(.82f,.5f,.3f),twilight*.9f);
}

namespace {
Json EncodeSceneData(const Scene& scene) {
    scene.ValidateHierarchy();
    Json list = Json::array();
    for (const auto& o : scene.objects) list.push_back(Encode(o));
    Json data = {
        {"format", "zeal-scene"}, {"version", 1}, {"objects", list},
        {"lighting", {
            {"mode", "editor"}, {"position", Vec(scene.lighting.position)},
            {"background", Vec(scene.lighting.background)},
            {"ambientColor", Vec(scene.lighting.ambientColor)},
            {"ambientIntensity", scene.lighting.ambientIntensity}
        }},
        {"editorView", {
            {"showGrid", scene.view.showGrid},
            {"highlightSelection", scene.view.highlightSelection},
            {"showHelpers", scene.view.showHelpers}
        }},
        {"dayNight", {
            {"enabled", scene.dayNight.enabled}, {"angle", scene.dayNight.angle},
            {"duration", scene.dayNight.duration}, {"radius", scene.dayNight.radius},
            {"sun", scene.dayNight.sun}, {"moon", scene.dayNight.moon},
            {"sunVisual", scene.dayNight.sunVisual}, {"moonVisual", scene.dayNight.moonVisual}
        }}
    };
    if (scene.view.hasCamera) {
        data["editorView"]["camera"] = {
            {"position", Vec(scene.view.position)}, {"yaw", scene.view.yaw},
            {"pitch", scene.view.pitch}, {"fov", scene.view.fov},
            {"near", scene.view.nearPlane}, {"far", scene.view.farPlane}
        };
    }
    return data;
}

} // namespace

void Scene::Save(const std::filesystem::path& path) const {
    Write(path, EncodeSceneData(*this));
}

Scene Scene::Load(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("Could not open: " + path.string());
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return FromJsonString(text);
}

std::string Scene::ToJsonString() const {
    return EncodeSceneData(*this).dump();
}

Scene Scene::FromJsonString(const std::string& text) {
    const Json data = Json::parse(text);
    const auto format = data.value("format", std::string{});
    if ((format != "zeal-scene" && format != "myengine-scene") || data.at("version") != 1)
        throw std::runtime_error("Unsupported format.");
    const auto& list = data.at("objects");
    if (!list.is_array() || list.size() > 10000) throw std::runtime_error("Invalid object list.");
    Scene scene;
    if (data.contains("lighting")) {
        const auto& l = data.at("lighting");
        if (l.contains("position")) scene.lighting.position = ReadVec(l.at("position"));
        if (l.contains("background")) scene.lighting.background = ReadVec(l.at("background"));
        if (l.contains("ambientColor")) scene.lighting.ambientColor = ReadVec(l.at("ambientColor"));
        scene.lighting.ambientIntensity = Number(l, "ambientIntensity", scene.lighting.ambientIntensity, 0.f, 1000.f);
        for (int i = 0; i < 3; ++i)
            if (scene.lighting.background[i] < 0 || scene.lighting.background[i] > 1 ||
                scene.lighting.ambientColor[i] < 0 || scene.lighting.ambientColor[i] > 1)
                throw std::runtime_error("Invalid scene color.");
    }
    if (data.contains("editorView")) {
        const auto& v = data.at("editorView");
        scene.view.showGrid = v.value("showGrid", true);
        scene.view.highlightSelection = v.value("highlightSelection", true);
        scene.view.showHelpers = v.value("showHelpers", true);
        if (v.contains("camera")) {
            const auto& c = v.at("camera");
            scene.view.position = ReadVec(c.at("position"));
            scene.view.yaw = Number(c, "yaw", -125.f, -100000.f, 100000.f);
            scene.view.pitch = Number(c, "pitch", -22.f, -89.f, 89.f);
            scene.view.fov = Number(c, "fov", 55.f, 10.f, 120.f);
            scene.view.nearPlane = Number(c, "near", .05f, .00001f, 1000.f);
            scene.view.farPlane = Number(c, "far", 1000.f, scene.view.nearPlane + .00001f, 100000.f);
            scene.view.hasCamera = true;
        }
    }
    if (data.contains("dayNight")) {
        const auto& c = data.at("dayNight");
        scene.dayNight.enabled = c.value("enabled", false);
        scene.dayNight.angle = Number(c, "angle", 0.f, 0.f, 360.f);
        scene.dayNight.duration = Number(c, "duration", 60.f, .1f, 100000.f);
        scene.dayNight.radius = Number(c, "radius", 40.f, .01f, 100000.f);
        scene.dayNight.sun = Id(c, "sun");
        scene.dayNight.moon = Id(c, "moon");
        scene.dayNight.sunVisual = Id(c, "sunVisual");
        scene.dayNight.moonVisual = Id(c, "moonVisual");
    }
    std::unordered_set<uint32_t> ids;
    for (const auto& item : list) {
        auto object = Decode(item);
        if (!object.id || !ids.insert(object.id).second) throw std::runtime_error("Duplicate or invalid ID.");
        const uint32_t ns = object.id >> kIdNamespaceShift;
        const uint32_t local = object.id & kIdLocalMask;
        if (ns == 0 && local < kIdLocalMask) {
            scene.nextId = std::max(scene.nextId, local + 1);
        }
        scene.objects.push_back(std::move(object));
    }
    scene.ValidateHierarchy();
    scene.UpdateDayNight(0);
    return scene;
}

std::string Scene::EncodeObjectJson(const GameObject& object) {
    return Encode(object).dump();
}

GameObject Scene::DecodeObjectJson(const std::string& text) {
    return Decode(Json::parse(text));
}


void Scene::SavePrefab(const GameObject& object,const std::filesystem::path& path) {
    auto data=Encode(object);data.erase("id");data["parent"]=0;
    data.erase("scriptObjects");
    Write(path,{{"format","zeal-prefab"},{"version",1},{"object",data}});
}

GameObject Scene::LoadPrefab(const std::filesystem::path& path){auto object=Decode(Read(path,"zeal-prefab","myengine-prefab").at("object"));object.parent=0;return object;}
