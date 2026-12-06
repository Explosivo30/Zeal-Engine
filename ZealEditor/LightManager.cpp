#include <cmath>
#include <iterator>
#include "LightManager.h"
#include <gtc/type_ptr.hpp>

namespace {
struct Packed3 {float x,y,z;};
Packed3 Pack(const glm::vec3& p){return {p.x,p.y,p.z};}
}
void LightManager::Initialize(GLuint program) {
    auto location=[program](const char* name){return glGetUniformLocation(program,name);};
    ambientColor=location("ambientColor");ambientIntensity=location("ambientIntensity");
    directionalCount=location("totalDirectionals");spotCount=location("totalFlashLights");pointCount=location("totalPoints");
    const char* directionNames[]={"lightDirection[0]","lightColor[0]","lightIntensity[0]","lightIsVisible[0]"};
    const char* spotNames[]={"flashLightPosition[0]","flashLightForward[0]","flashLightColor[0]","flashLightIntensity[0]",
        "flashLightInCircle[0]","flashLightOutCircle[0]","flashLightRange[0]","flashLightEnabled[0]"};
    const char* pointNames[]={"pointPosition[0]","pointColor[0]","pointIntensity[0]","pointRange[0]"};
    for(size_t i=0;i<directional.size();++i)directional[i]=location(directionNames[i]);
    for(size_t i=0;i<spot.size();++i)spot[i]=location(spotNames[i]);
    for(size_t i=0;i<point.size();++i)point[i]=location(pointNames[i]);
}
void LightManager::Apply(const Scene& scene,const glm::vec3& cameraPosition,const glm::vec3& cameraForward) const {
    std::array<Packed3,MaximumLights> directions{},colors{},spotPositions{},spotDirections{},spotColors{},pointPositions{},pointColors{};
    std::array<float,MaximumLights> intensity{},visible{},spotIntensity{},inner{},outer{},range{},pointIntensity{},pointRange{};
    std::array<int,MaximumLights> spotEnabled{};
    int total=0,totalSpots=0,totalPoints=0;
    for(const auto& o:scene.objects) {
        if(!o.light||!o.light->enabled||!scene.IsVisible(o.id))continue;
        const auto& light=*o.light;const auto matrix=scene.WorldMatrix(o.id);
        const glm::vec3 position=light.followCamera?cameraPosition:glm::vec3(matrix[3]);
        const glm::vec3 direction=light.followCamera?cameraForward:glm::normalize(glm::mat3(matrix)*glm::vec3(0,0,-1));
        if(light.type==LightType::Directional&&total<MaximumLights) {
            directions[total]=Pack(direction);colors[total]=Pack(light.color);intensity[total]=light.intensity;visible[total]=1;++total;
        }else if(light.type==LightType::Spot&&totalSpots<MaximumLights) {
            const int i=totalSpots++;spotPositions[i]=Pack(position);spotDirections[i]=Pack(direction);spotColors[i]=Pack(light.color);
            spotIntensity[i]=light.intensity;inner[i]=std::cos(glm::radians(light.innerAngle));
            outer[i]=std::cos(glm::radians(light.outerAngle));range[i]=light.range;spotEnabled[i]=1;
        }else if(light.type==LightType::Point&&totalPoints<MaximumLights) {
            const int i=totalPoints++;pointPositions[i]=Pack(position);pointColors[i]=Pack(light.color);
            pointIntensity[i]=light.intensity;pointRange[i]=light.range;
        }
    }
    glUniform3fv(ambientColor,1,glm::value_ptr(scene.lighting.ambientColor));glUniform1f(ambientIntensity,scene.lighting.ambientIntensity);
    glUniform1i(directionalCount,total);glUniform1i(spotCount,totalSpots);glUniform1i(pointCount,totalPoints);
    if(total) {
        glUniform3fv(directional[0],total,&directions[0].x);glUniform3fv(directional[1],total,&colors[0].x);
        glUniform1fv(directional[2],total,intensity.data());glUniform1fv(directional[3],total,visible.data());
    }
    if(totalSpots) {
        glUniform3fv(spot[0],totalSpots,&spotPositions[0].x);glUniform3fv(spot[1],totalSpots,&spotDirections[0].x);
        glUniform3fv(spot[2],totalSpots,&spotColors[0].x);glUniform1fv(spot[3],totalSpots,spotIntensity.data());
        glUniform1fv(spot[4],totalSpots,inner.data());glUniform1fv(spot[5],totalSpots,outer.data());
        glUniform1fv(spot[6],totalSpots,range.data());glUniform1iv(spot[7],totalSpots,spotEnabled.data());
    }
    if(totalPoints) {
        glUniform3fv(point[0],totalPoints,&pointPositions[0].x);glUniform3fv(point[1],totalPoints,&pointColors[0].x);
        glUniform1fv(point[2],totalPoints,pointIntensity.data());glUniform1fv(point[3],totalPoints,pointRange.data());
    }
}

