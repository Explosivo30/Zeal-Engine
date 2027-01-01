#include "../EngineRuntimeZeal/ZealConstants.h"
#include "Physics.h"
#include "Assets.h"
#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace {
constexpr JPH::ObjectLayer StaticLayer=0,PlayerLayer=1;
constexpr float FixedStep=1.f/120.f;
JPH::Vec3 J(const glm::vec3& v){return {v.x,v.y,v.z};}
glm::vec3 G(JPH::Vec3Arg v){return {v.GetX(),v.GetY(),v.GetZ()};}
struct JoltRuntime {
    JoltRuntime(){JPH::RegisterDefaultAllocator();JPH::Factory::sInstance=new JPH::Factory();JPH::RegisterTypes();}
    ~JoltRuntime(){JPH::UnregisterTypes();delete JPH::Factory::sInstance;JPH::Factory::sInstance=nullptr;}
};
void EnsureJolt(){static JoltRuntime runtime;}
class BroadPhase final:public JPH::BroadPhaseLayerInterface {
public:
    JPH::uint GetNumBroadPhaseLayers() const override{return 2;}
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override{return JPH::BroadPhaseLayer(static_cast<JPH::BroadPhaseLayer::Type>(layer));}
};
class PairFilter final:public JPH::ObjectLayerPairFilter {
public:bool ShouldCollide(JPH::ObjectLayer a,JPH::ObjectLayer b) const override{return a==PlayerLayer||b==PlayerLayer;}
};
class BroadFilter final:public JPH::ObjectVsBroadPhaseLayerFilter {
public:bool ShouldCollide(JPH::ObjectLayer a,JPH::BroadPhaseLayer b) const override{return a==PlayerLayer||b==JPH::BroadPhaseLayer(PlayerLayer);}
};
JPH::RefConst<JPH::Shape> Shape(const JPH::ShapeSettings::ShapeResult& result) {
    if(result.HasError())throw std::runtime_error("Invalid collider: "+std::string(result.GetError().c_str()));
    return result.Get();
}
std::filesystem::path AssetPath(const std::filesystem::path& root,const std::string& key) {
    std::filesystem::path path(key);
    if(path.is_absolute()||path.has_root_name())throw std::runtime_error("Collider path is outside the project folder.");
    for(const auto& part:path)if(part=="..")throw std::runtime_error("Collider path is outside the project folder.");
    return root/path;
}
JPH::RefConst<JPH::Shape> Capsule(float height,float radius) {
    JPH::CapsuleShapeSettings capsule(height*.5f-radius,radius);
    auto inner=Shape(capsule.Create());
    JPH::RotatedTranslatedShapeSettings offset(JPH::Vec3(0,height*.5f,0),JPH::Quat::sIdentity(),inner);
    return Shape(offset.Create());
}
}

struct PlayerController::State {
    BroadPhase broadPhase;
    PairFilter pairFilter;
    BroadFilter broadFilter;
    JPH::TempAllocatorImpl allocator{ZealConstants::Physics::TempAllocatorBytes};
    JPH::PhysicsSystem system;
    JPH::RefConst<JPH::Shape> standing,ducking;
    JPH::Ref<JPH::CharacterVirtual> character;
    PlayerComponent settings;
    glm::vec3 spawn{0},velocity{0};
    double accumulator=0;
    bool crouched=false,jumpPending=false,jumping=false;
    float eyeHeight=1.62f;
    size_t colliderCount=0;

    void Refresh(){
        character->RefreshContacts(system.GetDefaultBroadPhaseLayerFilter(PlayerLayer),
            system.GetDefaultLayerFilter(PlayerLayer),{},{},allocator);
    }
    void Step(const PlayerInput& input) {
        auto broad=system.GetDefaultBroadPhaseLayerFilter(PlayerLayer);
        auto filter=system.GetDefaultLayerFilter(PlayerLayer);
        if(input.crouch!=crouched){
            if(character->SetShape(input.crouch?ducking:standing,.015f,broad,filter,{},{},allocator))
                crouched=input.crouch;
        }
        bool grounded=character->GetGroundState()==JPH::CharacterBase::EGroundState::OnGround&&!jumping;
        if(grounded)velocity.y=0;
        const bool jump=jumpPending&&grounded;
        jumpPending=false;
        if(grounded&&!jump){
            const float speed=glm::length(glm::vec2(velocity.x,velocity.z));
            if(speed>0){
                const float remaining=std::max(0.f,speed-std::max(speed,settings.stopSpeed)*settings.friction*FixedStep);
                velocity.x*=remaining/speed;velocity.z*=remaining/speed;
            }
        }
        const float yaw=glm::radians(input.yaw);
        const glm::vec3 forward(std::cos(yaw),0,std::sin(yaw)),right(-std::sin(yaw),0,std::cos(yaw));
        const float inputLength=glm::length(input.move);
        if(inputLength>.0001f){
            const auto direction=glm::normalize(forward*input.move.y+right*input.move.x);
            const float speed=crouched?settings.crouchSpeed:input.walk?settings.walkSpeed:settings.speed;
            const float wishSpeed=speed*std::min(inputLength,1.f);
            const float cap=grounded?wishSpeed:std::min(wishSpeed,settings.airSpeedCap);
            const float current=glm::dot(glm::vec3(velocity.x,0,velocity.z),direction);
            const float add=cap-current;
            if(add>0){
                const float acceleration=(grounded?settings.groundAcceleration:settings.airAcceleration)*wishSpeed*FixedStep;
                velocity+=direction*std::min(add,acceleration);
            }
        }
        if(jump){velocity.y=settings.jumpSpeed;jumping=true;}
        velocity.y-=settings.gravity*FixedStep;
        character->SetLinearVelocity(J(velocity));
        JPH::CharacterVirtual::ExtendedUpdateSettings update;
        update.mWalkStairsStepUp=JPH::Vec3(0,settings.stepHeight,0);
        update.mStickToFloorStepDown=JPH::Vec3(0,-settings.stepHeight,0);
        if(jumping&&velocity.y>0)update.mStickToFloorStepDown=JPH::Vec3::sZero();
        character->ExtendedUpdate(FixedStep,JPH::Vec3(0,-settings.gravity,0),update,broad,filter,{},{},allocator);
        velocity=G(character->GetLinearVelocity());
        // Feed the clipped velocity back to movement; collisions must not retain velocity into a wall/ceiling.
        for(const auto& contact:character->GetActiveContacts())if(contact.mHadCollision){
            const auto normal=G(contact.mContactNormal);
            const float into=glm::dot(velocity,normal);
            if(into<0)velocity-=normal*into;
        }
        character->SetLinearVelocity(J(velocity));
        if(character->GetGroundState()==JPH::CharacterBase::EGroundState::OnGround&&velocity.y<=.1f)jumping=false;
        const float target=crouched?settings.crouchEyeHeight:settings.eyeHeight;
        eyeHeight+=std::min(1.f,ZealConstants::Editor::Physics::EyeHeightResponse * FixedStep)*(target-eyeHeight);
        eyeHeight=std::min(eyeHeight,(crouched?settings.crouchHeight:settings.height)-.06f);
    }
};

PlayerController::PlayerController(const Scene& scene,const std::filesystem::path& assetRoot,uint32_t owner,
                                   const std::shared_ptr<PhysicsBuildProgress>& progress,
                                   AssetManager* assetManager) {
    EnsureJolt();state=std::make_unique<State>();
    const auto* player=scene.Find(owner);
    if(!player||!player->player||!player->player->enabled)throw std::runtime_error("FPS player not found.");
    auto& s=*state;s.settings=*player->player;s.eyeHeight=s.settings.eyeHeight;
    s.spawn=glm::vec3(scene.WorldMatrix(owner)[3]);
    s.system.Init(ZealConstants::Editor::Physics::MaxBodies, 0, ZealConstants::Editor::Physics::MaxBodyPairs, ZealConstants::Editor::Physics::MaxContacts,s.broadPhase,s.broadFilter,s.pairFilter);
    s.system.SetGravity(JPH::Vec3(0,-s.settings.gravity,0));
    std::unordered_map<std::string,std::vector<Vertex>> meshes;
    auto vertices=[&](const std::string& key)->const std::vector<Vertex>&{
        auto found=meshes.find(key);if(found!=meshes.end())return found->second;
        return meshes.emplace(key,ReadOBJ(AssetPath(assetRoot,key),NormalsMode::Preserve,progress?&progress->cancel:nullptr)).first->second;
    };
    if(progress)for(const auto& object:scene.objects)
        if(object.id!=owner&&object.collider&&object.collider->enabled&&scene.IsVisible(object.id))++progress->total;
    for(const auto& object:scene.objects){
        if(progress&&progress->cancel)throw std::runtime_error("Collision loading cancelled.");
        if(object.id==owner||!object.collider||!object.collider->enabled||!scene.IsVisible(object.id))continue;
        const auto& collider=*object.collider;const auto matrix=scene.WorldMatrix(object.id);
        glm::vec3 minimum(-.5f),maximum(.5f);
        const MeshAsset* meshAsset=nullptr;
        const std::vector<Vertex>* mesh=nullptr;
        if(!object.mesh.empty()&&(collider.useMeshBounds||collider.type==ColliderType::Mesh)){
            if(assetManager!=nullptr){
                meshAsset=assetManager->GetMeshAsset(object.mesh);
            }
            if(meshAsset!=nullptr&&!meshAsset->vertices.empty()){
                minimum=glm::vec3(std::numeric_limits<float>::max());maximum=-minimum;
                for(const auto& vertex:meshAsset->vertices){minimum=glm::min(minimum,vertex.position);maximum=glm::max(maximum,vertex.position);}
            }else if(object.mesh!="builtin:cube"){
                if(object.mesh.rfind("runtime:",0)==0||object.mesh.rfind("builtin:",0)==0){
                    if(collider.type==ColliderType::Mesh){
                        if(progress)++progress->completed;
                        continue;
                    }
                }else{
                    mesh=&vertices(object.mesh);minimum=glm::vec3(std::numeric_limits<float>::max());maximum=-minimum;
                    for(const auto& vertex:*mesh){minimum=glm::min(minimum,vertex.position);maximum=glm::max(maximum,vertex.position);}
                }
            }
        }
        if(!collider.useMeshBounds){minimum=collider.center-collider.size*.5f;maximum=collider.center+collider.size*.5f;}
        else{minimum+=collider.center;maximum+=collider.center;}
        const glm::vec3 center=glm::vec3(matrix*glm::vec4((minimum+maximum)*.5f,1));
        JPH::RefConst<JPH::Shape> shape;
        if(collider.type==ColliderType::Mesh&&(meshAsset!=nullptr||mesh!=nullptr)){
            JPH::TriangleList triangles;
            if(meshAsset!=nullptr){
                if(!meshAsset->indices.empty()){
                    triangles.reserve(meshAsset->indices.size()/3);
                    for(size_t i=0;i+2<meshAsset->indices.size();i+=3){
                        const std::uint32_t i0=meshAsset->indices[i];
                        const std::uint32_t i1=meshAsset->indices[i+1];
                        const std::uint32_t i2=meshAsset->indices[i+2];
                        if(i0>=meshAsset->vertices.size()||i1>=meshAsset->vertices.size()||i2>=meshAsset->vertices.size())continue;
                        const auto a=glm::vec3(matrix*glm::vec4(meshAsset->vertices[i0].position+collider.center,1))-center;
                        const auto b=glm::vec3(matrix*glm::vec4(meshAsset->vertices[i1].position+collider.center,1))-center;
                        const auto c=glm::vec3(matrix*glm::vec4(meshAsset->vertices[i2].position+collider.center,1))-center;
                        if(glm::length(glm::cross(b-a,c-a))<=1e-8f)continue;
                        triangles.emplace_back(J(a),J(b),J(c));
                    }
                }else{
                    triangles.reserve(meshAsset->vertices.size()/3);
                    for(size_t i=0;i+2<meshAsset->vertices.size();i+=3){
                        const auto a=glm::vec3(matrix*glm::vec4(meshAsset->vertices[i].position+collider.center,1))-center;
                        const auto b=glm::vec3(matrix*glm::vec4(meshAsset->vertices[i+1].position+collider.center,1))-center;
                        const auto c=glm::vec3(matrix*glm::vec4(meshAsset->vertices[i+2].position+collider.center,1))-center;
                        if(glm::length(glm::cross(b-a,c-a))<=1e-8f)continue;
                        triangles.emplace_back(J(a),J(b),J(c));
                    }
                }
            }else{
                triangles.reserve(mesh->size()/3);
                for(size_t i=0;i+2<mesh->size();i+=3){
                    const auto a=glm::vec3(matrix*glm::vec4((*mesh)[i].position+collider.center,1))-center;
                    const auto b=glm::vec3(matrix*glm::vec4((*mesh)[i+1].position+collider.center,1))-center;
                    const auto c=glm::vec3(matrix*glm::vec4((*mesh)[i+2].position+collider.center,1))-center;
                    if(glm::length(glm::cross(b-a,c-a))<=1e-8f)continue;
                    triangles.emplace_back(J(a),J(b),J(c));
                }
            }
            if(triangles.empty()){
                if(progress)++progress->completed;
                continue;
            }
            JPH::MeshShapeSettings settings(triangles);shape=Shape(settings.Create());
        }else{
            JPH::Array<JPH::Vec3> points;
            for(int x=0;x<2;++x)for(int y=0;y<2;++y)for(int z=0;z<2;++z)
                points.push_back(J(glm::vec3(matrix*glm::vec4(x?maximum.x:minimum.x,y?maximum.y:minimum.y,z?maximum.z:minimum.z,1))-center));
            JPH::ConvexHullShapeSettings settings(points);settings.mMaxConvexRadius=.005f;
            shape=Shape(settings.Create());
        }
        JPH::BodyCreationSettings body(shape,J(center),JPH::Quat::sIdentity(),JPH::EMotionType::Static,StaticLayer);
        body.mUserData=object.id;
        const auto id=s.system.GetBodyInterface().CreateAndAddBody(body,JPH::EActivation::DontActivate);
        if(id.IsInvalid())throw std::runtime_error("Could not create a collider for "+object.name);
        ++s.colliderCount;
        if(progress)++progress->completed;
    }
    s.system.OptimizeBroadPhase();
    s.standing=Capsule(s.settings.height,s.settings.radius);s.ducking=Capsule(s.settings.crouchHeight,s.settings.radius);
    JPH::CharacterVirtualSettings settings;settings.mShape=s.standing;
    settings.mMaxSlopeAngle=JPH::DegreesToRadians(s.settings.maxSlope);
    settings.mSupportingVolume=JPH::Plane(JPH::Vec3::sAxisY(),-s.settings.radius);
    settings.mCharacterPadding=.02f;settings.mPredictiveContactDistance=.1f;
    settings.mEnhancedInternalEdgeRemoval=true;settings.mBackFaceMode=JPH::EBackFaceMode::CollideWithBackFaces;
    s.character=new JPH::CharacterVirtual(&settings,J(s.spawn),JPH::Quat::sIdentity(),owner,&s.system);
    s.Refresh();
}
PlayerController::~PlayerController()=default;
void PlayerController::Update(float dt,const PlayerInput& input) {
    if(!std::isfinite(dt)||dt<0)return;
    auto& s=*state;s.jumpPending|=input.jumpPressed;
    s.accumulator+=std::min(static_cast<double>(dt), ZealConstants::Editor::Physics::MaxFrameSeconds);
    while(s.accumulator+1e-7>=FixedStep){s.Step(input);s.accumulator-=FixedStep;}
    if(Feet().y < ZealConstants::Editor::Physics::RespawnHeight)Respawn();
}
void PlayerController::Respawn(){
    auto& s=*state;s.character->SetPosition(J(s.spawn));s.character->SetLinearVelocity(JPH::Vec3::sZero());
    s.velocity=glm::vec3(0);s.accumulator=0;s.jumpPending=false;s.jumping=false;s.Refresh();
}
glm::vec3 PlayerController::Feet() const{return G(state->character->GetPosition());}
glm::vec3 PlayerController::Eye() const{return Feet()+glm::vec3(0,state->eyeHeight,0);}
glm::vec3 PlayerController::Velocity() const{return state->velocity;}
bool PlayerController::Grounded() const{return state->character->GetGroundState()==JPH::CharacterBase::EGroundState::OnGround&&!state->jumping;}
bool PlayerController::Crouched() const{return state->crouched;}
size_t PlayerController::ColliderCount() const{return state->colliderCount;}
const PlayerComponent& PlayerController::Settings() const{return state->settings;}

std::optional<glm::vec3> PlayerController::TraceStatic(const glm::vec3& start,const glm::vec3& end) const {
    JPH::RRayCast ray(JPH::RVec3(start.x,start.y,start.z),J(end-start));JPH::RayCastResult hit;
    if(state->system.GetNarrowPhaseQuery().CastRay(ray,hit))return start+(end-start)*hit.mFraction;
    return {};
}
