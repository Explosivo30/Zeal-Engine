#include "Characters.h"
#define _CRT_SECURE_NO_WARNINGS
#define CGLTF_IMPLEMENTATION
#pragma warning(push)
#pragma warning(disable:4996)
#include "../Dependencies/cgltf/cgltf.h"
#pragma warning(pop)
#include <gtc/type_ptr.hpp>
#include <gtc/quaternion.hpp>
#include <gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>
namespace {
struct Pose {glm::vec3 p{0},s{1};glm::quat q{1,0,0,0};};
glm::mat4 Matrix(const Pose& p){return glm::translate(glm::mat4(1),p.p)*glm::mat4_cast(p.q)*glm::scale(glm::mat4(1),p.s);}
void Check(bool b,const char* s){if(!b)throw std::runtime_error(s);}
}
struct CharacterLibrary::Asset {
 cgltf_data* data=nullptr;
 struct Part {std::unique_ptr<Model> mesh;std::string texture;};std::vector<Part> parts;
 ~Asset(){cgltf_free(data);}
 std::vector<Pose> Sample(const std::string& clip,float time) const {
  std::vector<Pose> pose(data->nodes_count);
  for(size_t i=0;i<pose.size();++i){const auto& n=data->nodes[i];pose[i].p=glm::make_vec3(n.translation);pose[i].s=glm::make_vec3(n.scale);pose[i].q=glm::quat(n.rotation[3],n.rotation[0],n.rotation[1],n.rotation[2]);}
  const cgltf_animation* animation=nullptr;
  for(size_t i=0;i<data->animations_count;++i)if(data->animations[i].name&&clip==data->animations[i].name)animation=&data->animations[i];
  if(!animation)return pose;
  for(size_t i=0;i<animation->channels_count;++i){const auto& c=animation->channels[i];const auto& s=*c.sampler;const size_t count=s.input->count;Check(count>0,"Animation clip has no samples");float end=0;cgltf_accessor_read_float(s.input,count-1,&end,1);
   float t=clip=="death"?std::min(time,end):end>0?std::fmod(std::max(0.f,time),end):0;size_t a=0;
   float ta=0,tb=0;for(size_t k=1;k<count;++k){cgltf_accessor_read_float(s.input,k,&tb,1);if(tb>t)break;a=k;}
   const size_t b=std::min(a+1,count-1);cgltf_accessor_read_float(s.input,a,&ta,1);cgltf_accessor_read_float(s.input,b,&tb,1);const float f=tb>ta?std::clamp((t-ta)/(tb-ta),0.f,1.f):0;
   float va[4]{},vb[4]{};const size_t width=c.target_path==cgltf_animation_path_type_rotation?4:3;
   Check(cgltf_accessor_read_float(s.output,a,va,width)&&cgltf_accessor_read_float(s.output,b,vb,width),"Invalid animation sample");auto& p=pose[c.target_node-data->nodes];
   if(width==4)p.q=glm::normalize(glm::slerp(glm::quat(va[3],va[0],va[1],va[2]),glm::quat(vb[3],vb[0],vb[1],vb[2]),f));
   else if(c.target_path==cgltf_animation_path_type_translation)p.p=glm::mix(glm::make_vec3(va),glm::make_vec3(vb),f);
   else if(c.target_path==cgltf_animation_path_type_scale)p.s=glm::mix(glm::make_vec3(va),glm::make_vec3(vb),f);
  }return pose;
 }
 std::vector<glm::mat4> Palette(const CharacterComponent& c) const {
  auto pose=Sample(c.clip,c.time),old=Sample(c.previousClip,c.previousTime);const float blend=std::clamp(c.blend,0.f,1.f);
  std::vector<glm::mat4> world(pose.size(),glm::mat4(1));std::vector<bool> done(pose.size());
  std::function<glm::mat4(size_t)> resolve=[&](size_t i){if(done[i])return world[i];auto& p=pose[i];p.p=glm::mix(old[i].p,p.p,blend);p.s=glm::mix(old[i].s,p.s,blend);p.q=glm::slerp(old[i].q,p.q,blend);const auto& n=data->nodes[i];world[i]=(n.parent?resolve(n.parent-data->nodes):glm::mat4(1))*Matrix(p);done[i]=true;return world[i];};
  const auto& skin=data->skins[0];std::vector<glm::mat4> result(skin.joints_count);
  for(size_t i=0;i<result.size();++i){float inverse[16];Check(cgltf_accessor_read_float(skin.inverse_bind_matrices,i,inverse,16),"Invalid bind pose");result[i]=resolve(skin.joints[i]-data->nodes)*glm::make_mat4(inverse);}
  return result;
 }
};
CharacterLibrary::CharacterLibrary(){glGenBuffers(1,&buffer);glGenTextures(1,&texture);}
CharacterLibrary::~CharacterLibrary(){cache.clear();glDeleteTextures(1,&texture);glDeleteBuffers(1,&buffer);}
CharacterLibrary::Asset& CharacterLibrary::Load(const std::string& key,AssetManager& assets){
 auto found=cache.find(key);if(found!=cache.end())return *found->second;
 auto asset=std::make_unique<Asset>();cgltf_options options{};const auto path=assets.Path(key);
 Check(cgltf_parse_file(&options,path.string().c_str(),&asset->data)==cgltf_result_success,"Could not read character glTF");
 Check(cgltf_load_buffers(&options,asset->data,path.string().c_str())==cgltf_result_success,"Character buffer is missing");
 Check(cgltf_validate(asset->data)==cgltf_result_success,"Invalid character glTF");
 Check(asset->data->skins_count==1&&asset->data->skins[0].joints_count<=256,"Unsupported skeleton");
 for(size_t m=0;m<asset->data->meshes_count;++m)for(size_t k=0;k<asset->data->meshes[m].primitives_count;++k){const auto& primitive=asset->data->meshes[m].primitives[k];
  const cgltf_accessor *pos=nullptr,*normal=nullptr,*uv=nullptr,*joints=nullptr,*weights=nullptr;
  for(size_t i=0;i<primitive.attributes_count;++i){const auto& a=primitive.attributes[i];if(a.type==cgltf_attribute_type_position)pos=a.data;else if(a.type==cgltf_attribute_type_normal)normal=a.data;else if(a.type==cgltf_attribute_type_texcoord&&a.index==0)uv=a.data;else if(a.type==cgltf_attribute_type_joints)joints=a.data;else if(a.type==cgltf_attribute_type_weights)weights=a.data;}
  Check(pos&&normal&&uv&&joints&&weights,"Incomplete skin attributes");std::vector<SkinnedVertex> vertices;
  for(size_t i=0;i<(primitive.indices?primitive.indices->count:pos->count);++i){const size_t n=primitive.indices?cgltf_accessor_read_index(primitive.indices,i):i;SkinnedVertex v{};
   Check(cgltf_accessor_read_float(pos,n,glm::value_ptr(v.position),3)&&cgltf_accessor_read_float(normal,n,glm::value_ptr(v.normal),3)&&cgltf_accessor_read_float(uv,n,glm::value_ptr(v.uv),2)&&cgltf_accessor_read_float(joints,n,glm::value_ptr(v.joints),4)&&cgltf_accessor_read_float(weights,n,glm::value_ptr(v.weights),4),"Invalid skinned vertex");
   for(int b=0;b<4;++b)Check(v.joints[b]<asset->data->skins[0].joints_count,"Invalid bone index");vertices.push_back(v);
  }
  std::string tex;auto* t=primitive.material?primitive.material->pbr_metallic_roughness.base_color_texture.texture:nullptr;
  if(t&&t->image&&t->image->uri)tex=(std::filesystem::path(key).parent_path()/t->image->uri).generic_string();
  asset->parts.push_back({std::make_unique<Model>(vertices),tex});
 }
 auto& result=*asset;cache.emplace(key,std::move(asset));return result;
}
void CharacterLibrary::Draw(const GameObject& object,AssetManager& assets,GLuint program){
 auto& a=Load(object.character->asset,assets);const auto palette=a.Palette(*object.character);
 glBindBuffer(GL_TEXTURE_BUFFER,buffer);glBufferData(GL_TEXTURE_BUFFER,palette.size()*sizeof(glm::mat4),palette.data(),GL_STREAM_DRAW);
 glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_BUFFER,texture);glTexBuffer(GL_TEXTURE_BUFFER,GL_RGBA32F,buffer);
 glUniform1i(glGetUniformLocation(program,"bonePalette"),1);glUniform1i(glGetUniformLocation(program,"skinned"),1);
 for(const auto& p:a.parts){glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,assets.GetTexture(p.texture,true));p.mesh->Render();}
 glUniform1i(glGetUniformLocation(program,"skinned"),0);glActiveTexture(GL_TEXTURE0);
}
void AnimateCharacter(CharacterComponent& c,const std::string& clip,float dt,float speed){
 if(c.clip!=clip){c.previousClip=c.clip;c.previousTime=c.time;c.clip=clip;c.time=0;c.blend=0;}
 c.time+=dt*speed;c.previousTime+=dt;c.blend=std::min(1.f,c.blend+dt/.15f);
}
void CharacterLibrary::Validate(AssetManager& assets){
 for(const auto* key:{"Assets/Characters/T.gltf","Assets/Characters/CT.gltf"}){auto& a=Load(key,assets);Check(a.parts.size()>0,"Character has no meshes");
  for(const auto* clip:{"idle","walk","run","left","right","back","crouch","jump","death"}){bool exists=false;for(size_t i=0;i<a.data->animations_count;++i)exists|=a.data->animations[i].name&&std::string(clip)==a.data->animations[i].name;Check(exists,"Required animation clip is missing");CharacterComponent c;c.clip=c.previousClip=clip;c.time=.2f;c.blend=1;auto pose=a.Palette(c);for(auto& m:pose)for(int x=0;x<4;++x)for(int y=0;y<4;++y)Check(std::isfinite(m[x][y]),"Matrix values must be finite");}
 }
}


#include "Editor.h"
void RunCharacterPlayTests(Editor& e,Renderer& renderer,AssetManager& assets,const std::filesystem::path& folder){
    std::filesystem::create_directories(folder);const auto count=e.scene.objects.size();
    for(int team=0;team<2;++team){
        e.characterTeam=team;e.StartPlay();Check(e.playerController!=nullptr,"FPS player not found");Check(e.playScene.objects.size()==count+2,"Both characters must spawn");
        const auto* spawn=e.playScene.Find(e.playCameraId);
        if(spawn->name.find("Spawn ")!=std::string::npos)Check(spawn->name.find(team?"Spawn CT":"Spawn T")!=std::string::npos,"Spawn does not match the team");
        e.thirdPerson=false;e.TickPlay(1.f/60.f);Check(!e.playScene.Find(e.avatarId)->meshVisible,"Player body visible in first person");
        e.thirdPerson=true;
        const glm::vec2 moves[]={{0,1},{0,-1},{-1,0},{1,0},{0,0},{0,0}};
        for(int scenario=0;scenario<6;++scenario){
            e.playerController->Respawn();e.playerInput={};e.playerInput.yaw=e.camera.yaw;
            for(int f=0;f<45;++f){e.playerInput.move=moves[scenario];e.playerInput.crouch=scenario==4;e.playerInput.jumpPressed=scenario==5&&f==20;e.TickPlay(1.f/60.f);}
            const auto* actor=e.playScene.Find(e.avatarId);Check(actor&&actor->character,"Missing avatar");
            Check(glm::length(actor->transform.position-e.playerController->Feet())<.001f,"Avatar is detached from its controller");
            auto view=e.camera;const auto offset=-view.Forward()*3.5f+glm::vec3(0,.4f,0);view.position+=offset;
            if(auto wall=e.playerController->TraceStatic(e.camera.position,view.position))view.position=*wall-glm::normalize(offset)*.2f;
            renderer.Resize(1280,720);renderer.Draw(e.playScene,assets,view,0,false);Check(glGetError()==GL_NO_ERROR,"Error rendering the map");
            renderer.CaptureViewport(folder/(std::string(team?"dust2-CT-":"dust2-T-")+std::to_string(scenario)+".tga"));
        }
        e.StopPlay();Check(e.scene.objects.size()==count&&!e.avatarId&&!e.partnerId,"Stop did not restore the scene");
    }
}
