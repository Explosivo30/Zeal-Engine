#include <cmath>
#include <iterator>
#include "AA4Import.h"
#include <gtc/matrix_transform.hpp>
#include <random>
#include <stdexcept>

Scene CreateAA4Scene() {
    Scene scene;scene.lighting.mode=LightingMode::AA4;
    scene.view.hasCamera=true;scene.view.showGrid=false;scene.view.highlightSelection=false;
    scene.view.position={4,3.5f,7};scene.view.fov=50;scene.view.nearPlane=.1f;scene.view.farPlane=200;
    const auto forward=glm::normalize(glm::vec3(0,-.5f,-6)-scene.view.position);
    scene.view.yaw=glm::degrees(std::atan2(forward.z,forward.x));scene.view.pitch=glm::degrees(std::asin(forward.y));
    auto celestial=[&](const char* name,const char* tag,const glm::vec3& color,float intensity) {
        GameObject light;light.name=name;light.tag=tag;light.mesh.clear();light.light=LightComponent{};
        light.light->color=color;light.light->intensity=intensity;return scene.Add(std::move(light));
    };
    const auto sun=celestial("Sol - luz direccional","sun",{1,.95f,.8f},1.f);
    GameObject visual;visual.name="Sol - modelo";visual.mesh="Assets/AA4/Modelos/Sun.obj";
    visual.texture="Assets/AA4/Texturas/Sun.png";visual.transform.scale=glm::vec3(.0001f);
    const auto sunVisual=scene.Add(visual);
    const auto moon=celestial("Luna - luz direccional","moon",{.4f,.5f,.8f},.4f);
    visual.name="Luna - modelo";visual.mesh="Assets/AA4/Modelos/Moon.obj";
    visual.texture="Assets/AA4/Texturas/Moon.png";visual.transform.scale=glm::vec3(1);
    const auto moonVisual=scene.Add(visual);
    GameObject floor;floor.name="Suelo AA4";floor.transform.position={0,-1.2f,-3};
    floor.transform.scale={20,.1f,20};floor.color={.35f,.6f,.25f,1};scene.Add(floor);
    const glm::vec3 positions[]={
        {-7,-.8f,-4},{0,-.8f,-4},{7,-.8f,-4},{-4,-.8f,-6},{4,-.8f,-6},
        {-8,-.8f,-7},{-3,-.8f,-8},{0,-.8f,-9},{3,-.8f,-8},{8,-.8f,-7},
        {-8,-.8f,-10},{-5,-.8f,-11},{0,-.8f,-12},{5,-.8f,-11},{8,-.8f,-10},
        {-8,-.8f,-12},{-4,-.8f,-12},{0,-.8f,-12},{4,-.8f,-12},{8,-.8f,-12},{0,-.8f,6}};
    const char* names[]={"troll","rock","Primarina","TapuFini"};
    const float low[]={.25f,.25f,.003f,.003f},high[]={.35f,.4f,.004f,.004f};
    std::mt19937 generator(4);std::uniform_int_distribution<int> choose(0,3);
    for(size_t i=0;i<std::size(positions);++i) {
        const int type=choose(generator);
        const float scale=std::uniform_real_distribution<float>(low[type],high[type])(generator);
        const float yaw=std::uniform_real_distribution<float>(0,360)(generator);
        GameObject object;object.name=std::string(names[type])+" "+std::to_string(i+1);
        object.mesh=std::string("Assets/AA4/Modelos/")+names[type]+".obj";
        object.texture=std::string("Assets/AA4/Texturas/")+names[type]+".png";
        auto matrix=glm::translate(glm::mat4(1),positions[i]);
        // AA4 used Rx*Ry*Rz; preserve that matrix when converting to the editor's Euler convention.
        matrix=glm::rotate(matrix,glm::radians(8.f),glm::vec3(1,0,0));
        matrix=glm::rotate(matrix,glm::radians(yaw),glm::vec3(0,1,0));
        matrix=glm::scale(matrix,glm::vec3(scale));
        const auto transform=Transform::FromMatrix(matrix);
        if(!transform)throw std::runtime_error("Could not convert an AA4 transform.");
        object.transform=*transform;scene.Add(std::move(object));
    }
    GameObject camera;camera.name="Main Camera AA4";camera.tag="MainCamera";camera.mesh.clear();
    camera.transform.position={0,.5f,4};camera.camera=CameraComponent{};const auto cameraId=scene.Add(camera);
    GameObject lamp;lamp.name="Linterna de camara";lamp.mesh.clear();lamp.parent=cameraId;
    lamp.light=LightComponent{};lamp.light->type=LightType::Spot;lamp.light->enabled=false;lamp.light->followCamera=true;
    scene.Add(lamp);
    scene.dayNight.enabled=true;scene.dayNight.sun=sun;scene.dayNight.moon=moon;
    scene.dayNight.sunVisual=sunVisual;scene.dayNight.moonVisual=moonVisual;
    scene.dayNight.angle=0;scene.dayNight.duration=60;scene.dayNight.radius=40;
    scene.UpdateDayNight(0);scene.ValidateHierarchy();return scene;
}
void EnsureAA4Scene(const std::filesystem::path& root) {
    const auto path=root/"Assets/Scenes/AA4_Iluminacion.zealscene";
    if(std::filesystem::exists(path))return;
    const auto scene=CreateAA4Scene();scene.Save(path);
    for(const char* stem:{"troll","rock","Primarina","TapuFini"}) {
        for(const auto& o:scene.objects)if(std::filesystem::path(o.mesh).stem()==stem) {
            const auto prefab=root/"Assets/Prefabs"/(std::string("AA4_")+stem+".prefab");
            if(!std::filesystem::exists(prefab))Scene::SavePrefab(o,prefab);
            break;
        }
    }
}
