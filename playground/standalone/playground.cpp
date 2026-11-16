// Interactive CPU physics playground (the panel's "No PhysX (Jolt)" mini-game). Rigid bodies run on Jolt,
// water and cloth on this project's own CPU solvers; rendering is ordinary OpenGL. No game installation is modified.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <wincodec.h>
#include <GL/gl.h>
#include <GL/glu.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <fstream>
#include <sstream>
#include <thread>
#include <mutex>
#include <memory>
#include <map>
#include <unordered_map>
#include <condition_variable>
#include <atomic>
#include <exception>
#include <xmmintrin.h>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "phys.h"
#include "overlay_ui.h"
#include "../../loader/par_ctl.h"
#include "../../loader/par_shortcuts.h"
#include "../../loader/me_carpet_policy.h"
#include "project_shortcuts.h"

namespace {
constexpr float dt = 1.0f / 60.0f;
constexpr int renderFPSLimit=240; // Default presentation cap; 0 means unlimited.
// Imported world: a 3-unit eye height represents roughly 1.7 physical metres.
constexpr float worldGravity=9.81f*(3.f/1.7f);
FILE* logFile;
double now() {
    static double frequency = [] { LARGE_INTEGER v; QueryPerformanceFrequency(&v); return double(v.QuadPart); }();
    LARGE_INTEGER v; QueryPerformanceCounter(&v); return v.QuadPart * 1000.0 / frequency;
}
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
struct Particle { PhVec3 position{0,0,0},velocity{0,0,0};float life=0,density=0;PhU32 id=0,flags=0;float frost=0,visualScale=1,visualStretch=0,visualFollow=0; };
PhParticleData particleData(Particle* p, PhU32* count) {
    PhParticleData data;
    data.numParticlesPtr = count;
    data.bufferPos = &p->position.x; data.bufferVel = &p->velocity.x;
    data.bufferFlag=&p->flags;data.bufferFlagByteStride=sizeof(Particle);
    data.bufferLife = &p->life; data.bufferDensity = &p->density; data.bufferId = &p->id;
    data.bufferPosByteStride = data.bufferVelByteStride = data.bufferLifeByteStride =
        data.bufferDensityByteStride = data.bufferIdByteStride = sizeof(Particle);
    return data;
}
#include "zerog.h"
#include "shooter.h"
struct IceSpark {PhVec3 position,velocity;float age=0;};
struct IceMesh {std::vector<PhVec3> triangles,hull,waterOffsets;PhConvexMesh* collision=nullptr;};
struct RabbitGlassShard {std::vector<PhVec3> triangles;PhVec3 center{0,0,0},half{0,0,0};PhConvexMesh* collision=nullptr;};
namespace glass { struct Piece; }
struct Box { PhActor* actor; PhVec3 half; bool dynamic, paddle;PhMat34 renderPose;
    shooter::BodyKind kind=shooter::BodyKind::Block;float life=0,health=100;PhVec3 home{0,0,0};int legacyObject=-1,demo=-1,glassPanel=-1,glassPiece=-1;unsigned bornStep=0;int lastSwitch=-1;
    int tint=-1;bool round=false,glassSettled=false,explosiveBall=false;float deepFloorHit=-1,iceAge=0,iceMeltStartAge=10,iceRebuildAt=10.5f,iceStabilize=0;unsigned iceMeltStartCount=0,iceMelted=0;PhVec3 icePrevious{0,0,0};std::shared_ptr<IceMesh> ice;std::shared_ptr<glass::Piece> glassShape;std::shared_ptr<RabbitGlassShard> rabbitShard;
    bool vacuumStored=false,vacuumHadCollisionDisabled=false,vacuumHadFluidCollisionDisabled=false;float vacuumScale=1,vacuumReleaseAge=-1;PhVec3 vacuumReleaseOrigin{0,0,0};
    unsigned bomb=0; // grenades: which gravity bomb this one becomes
    PhMat34 stepPose;PhVec3 drift{0,0,0},turn{0,0,0};bool moving=false;
    unsigned char shopRole=0,shopLevel=0;short shopRow=-1,shopSlot=-1;float shopSpeed=0; // Workshop parts: role, shelf row/bay/level, last speed for hard landings
};
enum class SceneKind {Tank,Rabbit,Legacy};
const char* sceneName(SceneKind kind){return kind==SceneKind::Legacy?"legacy_physix_2014":kind==SceneKind::Rabbit?"rabbit_open_floor":"fluid_tank";}
unsigned rabbitBatch(int capacity){return std::min(96u,std::max(1u,unsigned(capacity)/800u)*3u);}
unsigned rabbitSide(int capacity){return unsigned(std::ceil(std::sqrt(float(rabbitBatch(capacity)))));}
#include "rabbit_mesh.h"
#include "water_gun.h"
#include "weapon_mesh.h"
#include "weapon_animation.h"
#include "animated_weapon.h"
#include "demo_stations.h"
#include "glass.h"
#include "edited_layout.inl"
#include "openfloor.h"
#include "workshop.h"
#include "waterfall.h"
#include "debris_rocks.h"
#include "step_rate.h"
#include "legacy_scene.h"
#include "legacy_textures.inl"

struct Physics {
    PhPhysicsSDK* sdk = nullptr;
    PhScene* scene = nullptr;
    PhFluid* fluid = nullptr;
    ParCtl* ctl = nullptr;
    PhU32 count = 0;
    unsigned stepNumber = 0;
    unsigned sceneGeneration=0;
    SceneKind activeScene=SceneKind::Tank;
    bool rabbitAvailable=false;
    bool gunPreset=false;
    bool combatEnabled=false;
    shooter::Stats combat;
    std::vector<shooter::Effect> effects;std::vector<IceSpark> iceSparks;
    std::vector<shooter::Respawn> respawns;
    float weaponCooldown=0;
    float ballCooldown=0;
    unsigned ballSequence=0;
    watergun::Ammo lastAmmo=watergun::Ammo::Explosive;
    struct FluidForces {std::vector<PhVec3> values;std::vector<PhU32> ids;};
    std::deque<FluidForces> forceBatches,zeroBatches,stormBatches;
    unsigned zeroWaterSeeded=0,vacuumThinned=0;std::vector<float> zeroGrid;
    // Surface-tension stand-in for weightless water: acceleration per unit of offset from the local centroid, capped per step.
    static constexpr float zeroCohesion=30.f,zeroPullLimit=.12f;
    RabbitMesh rabbit;
    PhTriangleMesh* rabbitCollision=nullptr;PhTriangleMesh* glassRabbitCollision=nullptr;std::vector<std::shared_ptr<RabbitGlassShard>> glassRabbitPieces;
    LegacyScene legacy;
    struct Curtain {unsigned object;PhCloth* cloth=nullptr;PhU32 count=0,indexCount=0,dirty=0;
        std::vector<PhVec3> positions,normals;std::vector<PhU32> indices;};
    std::vector<std::unique_ptr<Curtain>> curtains;
    PhActor* playerCollider=nullptr;PhVec3 previousPlayerEye{0,0,0};bool havePreviousPlayerEye=false;
    std::array<demos::State,demos::Count> stations{};int heldControl=-1;
    std::vector<Particle> houseWater;unsigned houseWaterCursor=0;bool houseTankAwake=false;
    std::array<unsigned,demos::Count> switchLastHit{};std::array<bool,demos::Count> switchHadHit{};
    glass::Cache glassCache;unsigned brokenGlass=0,glassShardsCreated=0,glassShardsRetired=0;
    std::vector<Particle> particles, seed, hashBuffer;
    std::vector<Box> boxes;
    std::array<float, 240> history{};
    std::array<unsigned char,240> historyFlags{};
    unsigned historyCount = 0;unsigned gameplayStep=0;double gameplayAccumulator=0;bool gameplayTick=true;double simulatedSeconds=0;float lastStepSeconds=1.f/60;
    // Shadows the fixed step: Plus and Max vary it per step. Gameplay ticks stay at 60 Hz whatever the rate.
    float dt=1.f/60;unsigned gameplayTicks=1;double lastStepMS=0;
    float keepPerStep(float keep)const{return dt==1.f/60?keep:powf(keep,dt*60);}
    template<class Work> void eachGameplayTick(Work work){const unsigned first=gameplayStep;for(unsigned tick=0;tick<gameplayTicks;++tick){gameplayStep=first+tick;work(tick);}gameplayStep=first;}
    double smoothedMS = 0, lastMS = 0;
    unsigned parallelThisStep = 0, helpersThisStep = 0, tasksThisStep = 0;
    int executionLevel=1,baseCapacity=12000;
    struct WaterRecord {PhU32 id=0;bool asleep=false;Particle particle{};unsigned createdStep=0;double deepFloorHit=-1;
        uint64_t representative=0;PhVec3 mergeOffset{0,0,0};bool releasePending=false;float frost=0;bool vacuumStored=false,vacuumReleaseVisual=false;PhVec3 vacuumReleaseOrigin{0,0,0};};
    struct WaterDelete {std::vector<PhU32> ids,flags;};
    std::map<uint64_t,WaterRecord> water;
    std::vector<uint64_t> waterBirth;std::vector<WaterRecord*> waterRecord;std::map<uint64_t,WaterRecord*> asleepIndex;PhU32 waterIdLimit=0;
    std::vector<unsigned> waterQuiet,waterSeen,nozzleBirthStep,vacuumTouched;std::vector<float> vacuumParticleScale;std::vector<PhVec3> nozzleBirthPosition,nozzleRenderOrigin;std::vector<unsigned char> nozzleRenderShift;std::vector<uint64_t> deepWaterQueue;
    bool deepFloorReady=false;PhVec3 deepFloorMin{0,0,0},deepFloorMax{0,0,0};
    std::vector<PhU32> createdIds;PhU32 createdIdCount=0;
    std::deque<WaterDelete> waterDeletes;
    PhVec3 barrelPoint{0,0,0},muzzleOrigin{0,0,0},jetDirection{0,0,-1};unsigned jetStep=0;bool mayHaveMergedWater=false,mayHaveReleasedWater=false,hasChilledWater=false,hasNozzleWater=false;unsigned lastNozzleStep=0;
    uint64_t waterSequence=0;uint32_t waterRandom=0x71359acdu;
    static constexpr float rockFade=.9f;std::vector<DebrisRock> debrisRocks;unsigned rockCursor=0,rockClock=1,rockSteps=0;double rockMS=0;
    unsigned waterfallDrained=0,waterRetired=0,waterSlept=0,waterWoken=0,asleepCount=0,implosionBlasts=0,vacuumStoredWater=0;
    double totalStepMS=0;double timingSums[10]={},logicSums[12]={};unsigned timedSteps=0,timedWater=0;
    #include "water_lifecycle.inl"

    void initialize(int threads) {
        // The control block only carries the UI's mode and thread state here.
        static ParCtl control{};ctl=&control;ctl->hw_threads=int(std::max(1u,std::thread::hardware_concurrency()));ctl->threads=std::max(1,threads);ctl->enabled=1;
        sdk=new PhPhysicsSDK;
        rabbitAvailable=GetFileAttributesA("rabbit.ply")!=INVALID_FILE_ATTRIBUTES;
    }
    void mode(bool exact, int threads) {
        executionLevel=exact?1:0;
        if (!ctl) return;
        if(scene)scene->setThreads(exact?unsigned(threads):1u);
        InterlockedExchange((volatile LONG*)&ctl->threads, exact ? threads : 1);
        InterlockedExchange((volatile LONG*)&ctl->enabled, exact ? 1 : 0);
        ctl->effects_mode = 0; ctl->effects_promax = 0;
        historyCount = 0; history.fill(0); smoothedMS = 0;
        parallelThisStep = helpersThisStep = tasksThisStep = 0;
    }
    PhActor* actor(PhActorDesc& desc) {
        PhActor* result = scene->createActor(desc);
        require(result != nullptr, "Cannot create scene geometry."); return result;
    }
    void box(PhVec3 position, PhVec3 half, bool dynamic = false, bool paddle = false, float angle = 0,PhMaterialIndex material=0) {
        PhBoxShapeDesc shape; shape.dimensions = half;shape.materialIndex=material;
        PhActorDesc desc; desc.globalPose.t = position; desc.globalPose.M.rotZ(angle); desc.shapes.pushBack(&shape);
        PhBodyDesc body;
        if (dynamic || paddle) { desc.body = &body; desc.density = 180; if (paddle) body.flags |= PH_BF_KINEMATIC; }
        boxes.push_back({actor(desc), half, dynamic, paddle,desc.globalPose});
    }
    void ensureRabbit(){
        if(rabbitCollision)return;
        require(rabbitAvailable,"Rabbit assets missing. Run the launcher with -BunnyMesh pointing to your local bunny.ply.");rabbit.load("rabbit.ply");
        PhTriangleMeshDesc desc;desc.numVertices=(PhU32)rabbit.vertices.size();desc.numTriangles=(PhU32)rabbit.indices.size()/3;
        desc.points=rabbit.vertices.data();desc.triangles=rabbit.indices.data();desc.pointStrideBytes=sizeof(PhVec3);desc.triangleStrideBytes=sizeof(PhU32)*3;
        rabbitCollision=sdk->createTriangleMesh(desc);require(rabbitCollision!=nullptr,"Cannot create rabbit collision mesh.");
        std::vector<PhVec3> scaled=rabbit.vertices;for(auto& p:scaled)p*=1.68720746f;
        desc.points=scaled.data();glassRabbitCollision=sdk->createTriangleMesh(desc);require(glassRabbitCollision!=nullptr,"Cannot create glass rabbit collision.");
    }
    uint64_t renderRevision()const{return (uint64_t(sceneGeneration)<<32)|stepNumber;}
    #include "legacy_physics.inl"
    #include "demo_physics.inl"
    #include "zerog_physics.inl"
    #include "hurricane_physics.inl"
    #include "openfloor_physics.inl"
    #include "waterfall_physics.inl"
    #include "debris_physics.inl"
    #include "glass_physics.inl"
    #include "house_physics.inl"
    #include "workshop_physics.inl"
    void reset(int capacity){reset(capacity,activeScene,gunPreset,combatEnabled);}
    void reset(int capacity,SceneKind requested,bool gun=false,bool combatScene=false) {
        baseCapacity=capacity;
        if(requested==SceneKind::Rabbit)ensureRabbit();
        if(requested==SceneKind::Legacy){ensureLegacy();ensureRabbit();ensureGlass();ensureGlassRabbitPieces();}
        if (scene) { sdk->releaseScene(*scene); scene = nullptr; fluid = nullptr; }
        glassCache.releaseFractures(sdk);
        for(auto& b:boxes)if(b.ice && b.ice->collision){sdk->releaseConvexMesh(*b.ice->collision);b.ice->collision=nullptr;}
        curtains.clear();playerCollider=nullptr;havePreviousPlayerEye=false;activeScene=requested;gunPreset=gun && requested!=SceneKind::Tank;combatEnabled=gunPreset && combatScene;
        combat={};effects.clear();iceSparks.clear();respawns.clear();forceBatches.clear();weaponCooldown=ballCooldown=0;ballSequence=0;lastAmmo=watergun::Ammo::Explosive;
        stations={};jetStep=0;waterfallDrained=0;debrisRocks.clear();rockCursor=0;++rockClock;heldControl=-1;switchLastHit={};switchHadHit={};houseWater.clear();houseWaterCursor=0;houseTankAwake=false;zeroWaterSeeded=0;vacuumThinned=0;zeroBatches.clear();stormBatches.clear();brokenGlass=glassShardsCreated=glassShardsRetired=0;shopPuffs.clear();
        water.clear();asleepIndex.clear();waterDeletes.clear();deepWaterQueue.clear();deepFloorReady=false;mayHaveMergedWater=mayHaveReleasedWater=hasChilledWater=hasNozzleWater=false;lastNozzleStep=0;waterSequence=0;waterRandom=0x71359acdu;waterRetired=waterSlept=waterWoken=asleepCount=implosionBlasts=vacuumStoredWater=0;totalStepMS=0;
        waterBirth.assign(65535,0);waterRecord.assign(65535,nullptr);waterIdLimit=0;waterQuiet.assign(65535,0);waterSeen.assign(65535,0);nozzleBirthStep.assign(65535,0);vacuumTouched.assign(65535,0);vacuumParticleScale.assign(65535,1);nozzleBirthPosition.resize(65535);nozzleRenderOrigin.resize(65535);nozzleRenderShift.assign(65535,0);createdIds.resize(65535);createdIdCount=0;
        ++sceneGeneration;bool open=activeScene!=SceneKind::Tank;
        boxes.clear(); count = 0; stepNumber = 0;gameplayStep=0;gameplayAccumulator=0;gameplayTick=true;gameplayTicks=1;dt=1.f/60;simulatedSeconds=0;lastStepSeconds=1.f/60; smoothedMS = 0; historyCount = 0; history.fill(0);
        parallelThisStep = helpersThisStep = tasksThisStep = 0;
        PhSceneDesc desc; desc.gravity = PhVec3(0, -worldGravity, 0);
        scene = sdk->createScene(desc); require(scene != nullptr, "Cannot create CPU scene.");scene->setThreads(unsigned(std::max(1,int(ctl->threads))));
        scene->getMaterialFromIndex(0)->setRestitution(0.1f);
        if(requested==SceneKind::Legacy){buildLegacy();buildDemoStations();buildZeroG();buildGlassHouse();buildHurricane();buildOpenFloor();buildWorkshop();buildWaterfall();setupDeepFloor();}
        else if(open){
            PhPlaneShapeDesc plane;PhActorDesc ground;ground.shapes.pushBack(&plane);actor(ground);
            PhTriangleMeshShapeDesc shape;shape.meshData=rabbitCollision;PhActorDesc model;model.shapes.pushBack(&shape);actor(model);
        }else{
        box({0, -0.25f, 0}, {6, 0.25f, 4.8f});
        // Tank walls are rendered as glass outlines below.
        box({-6.15f, 3, 0}, {0.15f, 3, 4.8f}); box({6.15f, 3, 0}, {0.15f, 3, 4.8f});
        box({0, 3, -4.95f}, {6, 3, 0.15f}); box({0, 3, 4.95f}, {6, 3, 0.15f});
        box({-1.2f, 1.7f, 0}, {1.8f, 0.18f, 1.6f}, false, false, -0.30f);
        box({2.7f, 0.8f, -1.6f}, {0.7f, 0.8f, 0.7f});
        box({0, 1.1f, 1.4f}, {0.20f, 1.0f, 1.2f}, false, true);
        box({2, 5, 1.5f}, {0.48f, 0.48f, 0.48f}, true);
        }
        unsigned nozzleSide=rabbitSide(capacity);
        particles.assign(65535, {}); seed.assign(gunPreset?0:std::min(waterLimit(),open?std::min(unsigned(capacity)/4,nozzleSide*nozzleSide*4):unsigned(capacity)*2/3), {}); hashBuffer.reserve(65535);
        // A deterministic falling block. Source data is independent of output buffers.
        for (size_t i = 0; i < seed.size(); ++i) {
            if(open){float offset=float(nozzleSide-1)*0.07f;
                seed[i].position=PhVec3(0.65f-offset+float(i%nozzleSide)*0.14f,rabbit.height+0.8f+float(i/(nozzleSide*nozzleSide))*0.14f,-offset+float((i/nozzleSide)%nozzleSide)*0.14f);
                seed[i].velocity=PhVec3(0,-3,0);seed[i].life=10;
            }else{seed[i].position = PhVec3(-4.6f + float(i % 19) * 0.18f,
                3.7f + float(i / (19 * 35)) * 0.18f, -3.1f + float((i / 19) % 35) * 0.18f);
            seed[i].velocity = PhVec3(1.4f, 0, 0); seed[i].life = 18;}
        }
        for(auto& p:seed)p.life=0;
        PhFluidDesc fd;fd.maxParticles=65535;
        fd.particleCreationIdWriteData.numIdsPtr=&createdIdCount;fd.particleCreationIdWriteData.bufferId=createdIds.data();fd.particleCreationIdWriteData.bufferIdByteStride=sizeof(PhU32);
        fd.particlesWriteData = particleData(particles.data(), &count);
        PhU32 seedCount = (PhU32)seed.size();if(seedCount)fd.initialParticleData = particleData(seed.data(), &seedCount);
        fluid = scene->createFluid(fd);
        require(fluid != nullptr && count == seedCount, "Cannot create CPU fluid.");
        syncWater();
        if(combatEnabled && requested!=SceneKind::Legacy)buildArena();
        sleepInitialObjects();
    }
    void drop() {
        if (boxes.size() < 48) box({1.5f, 7, 0}, {0.5f, 0.5f, 0.5f}, true);
    }
    #include "vacuum_gun.inl"
    #include "combat_physics.inl"
    #include "ice_surface.inl"
    #include "ice_mesh_physics.inl"
    #include "ice_lifecycle.inl"
    #include "ice_sparks.inl"
    #include "ice_physics.inl"
    #include "deep_floor.inl"
    void step(bool emitter,const watergun::Shot& shot={},float seconds=1.f/60) {
        double entireStepStart=now();dt=seconds;scene->setStepSeconds(dt);gameplayAccumulator+=dt;gameplayTicks=0;while(gameplayAccumulator+1e-7>=1.0/60.0){gameplayAccumulator-=1.0/60.0;++gameplayTicks;}gameplayTick=gameplayTicks>0;
        double logicMark=now();auto logicLap=[&](int k){double t=now();logicSums[k]+=t-logicMark;logicMark=t;};
        eachGameplayTick([&](unsigned){maintainWater();});logicLap(0);
        // All changes happen between completed steps, including live mode changes.
        watergun::Shot input=shot;
        if(playerCollider && !input.playerPresent){scene->releaseActor(*playerCollider);playerCollider=nullptr;}
        if(!input.playerPresent)havePreviousPlayerEye=false;
        if(activeScene==SceneKind::Legacy && input.playerPresent){PhVec3 center=input.eye-PhVec3(0,1.5f,0);
            if(!playerCollider){PhCapsuleShapeDesc shape;shape.radius=.38f;shape.height=2.1f;PhBodyDesc body;body.flags=PH_BF_KINEMATIC;
                PhActorDesc d;d.body=&body;d.density=80;d.globalPose.t=center;d.shapes.pushBack(&shape);playerCollider=actor(d);}
            else playerCollider->moveGlobalPosition(center);
            // Settled Plus/Max droplets are temporarily outside PhysX, so wake
            // a small patch around moving feet before the capsule reaches it.
            eachGameplayTick([&](unsigned){if(havePreviousPlayerEye && gameplayStep%3==0 && asleepCount){PhVec3 movement=input.eye-previousPlayerEye;movement.y=0;float travel=movement.magnitude();
                if(travel>.005f && travel<2.f){PhVec3 push=movement*(std::min(2.5f,travel/dt*.25f)/travel);push.y=.7f;
                    wakeWaterNear(input.eye-PhVec3(0,2.8f,0),1.2f,push,128);}}});
            previousPlayerEye=input.eye;havePreviousPlayerEye=true;}
        if(combatEnabled && input.firing && (input.viewRay || input.playerPresent)){PhVec3 segment=input.origin-input.eye;float length=segment.magnitude();
            if(length>.01f){segment/=length;PhVec3 hit;int index=-1;
                if(trace(input.eye,segment,hit,index) && (hit-input.eye).magnitude()<length+.02f)input.origin=hit-segment*.12f;}}
        if(combatEnabled){meltIce();advanceIceSparks();combatStep(input);vacuumGun(input);eachGameplayTick([&](unsigned){freezeWater(input);});}logicLap(1);
        if(activeScene==SceneKind::Legacy)glassImpacts();
        if(activeScene==SceneKind::Legacy && input.use)useDemoControl(input.eye);
        if(activeScene==SceneKind::Legacy)eachGameplayTick([&](unsigned){emitDemoStations(input);});logicLap(2);
        if(activeScene==SceneKind::Legacy)stepCurtains(input);logicLap(3);
        if(activeScene==SceneKind::Legacy){stepZeroG(input);logicLap(4);stepHurricane();}logicLap(5);
        if (emitter && !gunPreset)eachGameplayTick([&](unsigned){
            std::array<Particle, 96> injection{};
            bool open=activeScene==SceneKind::Rabbit;
            size_t batch=open?(gameplayStep%3==0?rabbitBatch(baseCapacity):0):std::max<size_t>(1,baseCapacity/400);
            PhU32 n=(PhU32)std::min({injection.size(),batch,particles.size()-count});unsigned side=rabbitSide(int(particles.size()));
            for (PhU32 i = 0; i < n; ++i) {
                if(open){float offset=float(side-1)*0.07f;
                    injection[i].position=PhVec3(0.65f-offset+float(i%side)*0.14f,rabbit.height+0.8f,-offset+float(i/side)*0.14f);
                    injection[i].velocity=PhVec3(0,-3,0);injection[i].life=10;
                }else{injection[i].position = PhVec3(-4.7f, 4.0f + float(i / 8) * 0.17f, -0.6f + float(i % 8) * 0.17f);
                    injection[i].velocity = PhVec3(5, -1.5f, 0); injection[i].life = 12;}
            }
            if(n)addWater(injection.data(),n);
        });
        if(gunPreset && input.firing && input.ammo==watergun::Ammo::Water){const PhVec3 sweepOrigin=muzzleOrigin,sweepDirection=jetDirection;eachGameplayTick([&](unsigned tick){std::array<Particle,64> spray{};
            auto jet=input;if(jetStep && jetStep+1==gameplayStep && (input.origin-muzzleOrigin).magnitudeSquared()<4){jet.hasPrevious=true;jet.previousOrigin=muzzleOrigin;jet.previousDirection=jetDirection;
                // One long step carries several ticks of gun movement.
                if(gameplayTicks>1){float along=float(tick+1)/float(gameplayTicks);jet.origin=sweepOrigin+(input.origin-sweepOrigin)*along;jet.direction=sweepDirection+(input.direction-sweepDirection)*along;jet.direction.normalize();}}
            jet.aheadSeconds=float(gameplayTicks-1-tick)/60.f;
            PhU32 n=watergun::particles(jet,spray.data(),unsigned(particles.size()-count),unsigned(baseCapacity),executionLevel==3?2u:1u);
            if(n){wakeWaterNear(input.origin,1);muzzleOrigin=jet.origin;jetDirection=jet.direction;jetStep=gameplayStep;barrelPoint=input.origin-input.direction*.45f;addWater(spray.data(),n,nullptr,true);}});}
        if(activeScene==SceneKind::Legacy)eachGameplayTick([&](unsigned){releaseHouseWater();trimGlassBudget();settleGlass();});logicLap(6);
        float time = float(simulatedSeconds);
        for (auto& b : boxes) if (b.paddle && (activeScene!=SceneKind::Legacy || stations[demos::Tank].running)) b.actor->moveGlobalPosition(PhVec3(2.4f * sinf(time * 1.25f), 1.1f, 1.4f)+(b.demo>=0?demos::center(unsigned(b.demo)):PhVec3(0,0,0)));
        unsigned previousParallel = ctl->calls_par;
        double start = now();
        scene->step(dt);
        // The UI's thread readout now reports the backend's own worker team.
        if(ctl->enabled && ctl->threads>1){++ctl->calls_par;ctl->last_woken=ctl->threads-1;ctl->last_tasks=ctl->threads;}
        lastMS = now() - start;logicMark=now();
        require(count <= particles.size(), "Invalid particle output count.");
        syncWater();logicLap(7);
        if(combatEnabled)stabilizeIce();
        if(combatEnabled)combatContacts();logicLap(8);
        if(activeScene==SceneKind::Legacy){cleanupDeepFloor();drainWaterfall();}logicLap(9);
        stepRocks();stepWorkshop();logicLap(10);
        parallelThisStep = ctl->calls_par - previousParallel;
        helpersThisStep = parallelThisStep ? ctl->last_woken : 0;
        tasksThisStep = parallelThisStep ? ctl->last_tasks : 0;
        smoothedMS = historyCount ? smoothedMS * 0.94 + lastMS * 0.06 : lastMS;
        historyFlags[historyCount%history.size()]=ctl->enabled?(parallelThisStep?OVL_STEP_PAR:OVL_STEP_SMALL):OVL_STEP_OFF;
        history[historyCount++ % history.size()] = (float)lastMS;
        ++stepNumber;gameplayStep+=gameplayTicks;lastStepSeconds=dt;simulatedSeconds+=dt;
        lastStepMS=now()-entireStepStart;{double parts[8];scene->stepTimings(parts);for(int i=0;i<8;++i)timingSums[i]+=parts[i];timingSums[8]+=lastStepMS-lastMS;timingSums[9]+=lastStepMS;++timedSteps;timedWater+=count;}totalStepMS=totalStepMS>0?totalStepMS*.95+(now()-entireStepStart)*.05:now()-entireStepStart;
    }
    uint64_t hash() {
        hashBuffer.assign(particles.begin(), particles.begin() + count);
        std::sort(hashBuffer.begin(), hashBuffer.end(), [](const Particle& a, const Particle& b) { return a.id < b.id; });
        uint64_t h = 14695981039346656037ull;
        auto bytes = [&h](const void* ptr, size_t n) { const auto* p = (const unsigned char*)ptr; for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; } };
        bytes(&count, sizeof count);
        bytes(&waterSequence,sizeof waterSequence);bytes(&waterRandom,sizeof waterRandom);bytes(&waterRetired,sizeof waterRetired);
        bytes(&houseTankAwake,sizeof houseTankAwake);bytes(&houseWaterCursor,sizeof houseWaterCursor);bytes(&switchLastHit,sizeof switchLastHit);bytes(&switchHadHit,sizeof switchHadHit);bytes(&implosionBlasts,sizeof implosionBlasts);bytes(&glassShardsRetired,sizeof glassShardsRetired);
        for(const auto& entry:water){bytes(&entry.first,sizeof entry.first);bytes(&entry.second.asleep,sizeof entry.second.asleep);
            if(entry.second.asleep){bytes(&entry.second.particle.position,sizeof(PhVec3));}}
        for (const auto& p : hashBuffer) {
            require(p.position.isFinite() && p.velocity.isFinite(), "Non-finite particle state.");
            bytes(&p.id, sizeof p.id); bytes(&p.position, sizeof p.position); bytes(&p.velocity, sizeof p.velocity);
        }
        for (const auto& b : boxes) if (b.dynamic || b.paddle) {
            PhMat34 pose = b.actor->getGlobalPose(); PhVec3 velocity = b.actor->getLinearVelocity();
            bytes(&pose, sizeof pose); bytes(&velocity, sizeof velocity);
            if(combatEnabled){bytes(&b.kind,sizeof b.kind);bytes(&b.life,sizeof b.life);bytes(&b.health,sizeof b.health);bytes(&b.glassPiece,sizeof b.glassPiece);bytes(&b.bornStep,sizeof b.bornStep);bytes(&b.lastSwitch,sizeof b.lastSwitch);bytes(&b.bomb,sizeof b.bomb);}
        }
        for(const auto& c:curtains){bytes(&c->count,4);for(const auto& p:c->positions){require(p.isFinite(),"Non-finite CPU curtain output.");bytes(&p,sizeof p);}}
        if(activeScene==SceneKind::Legacy){bytes(&brokenGlass,sizeof brokenGlass);bytes(&glassShardsCreated,sizeof glassShardsCreated);bytes(&heldControl,sizeof heldControl);for(const auto& s:stations){bytes(&s.running,sizeof s.running);bytes(&s.emitted,sizeof s.emitted);bytes(&s.toggles,sizeof s.toggles);}}
        for(const auto& r:debrisRocks){bytes(&r.position,sizeof r.position);bytes(&r.velocity,sizeof r.velocity);bytes(&r.life,sizeof r.life);bytes(&r.resting,sizeof r.resting);}
        if(combatEnabled){bytes(&combat,sizeof combat);for(const auto& e:effects){bytes(&e.kind,sizeof e.kind);bytes(&e.position,sizeof e.position);bytes(&e.age,sizeof e.age);bytes(&e.bomb,sizeof e.bomb);}}
        return h;
    }
    ~Physics() {
        if (sdk) { if (scene) sdk->releaseScene(*scene);for(auto& b:boxes)if(b.ice && b.ice->collision){sdk->releaseConvexMesh(*b.ice->collision);b.ice->collision=nullptr;}for(auto& p:glassRabbitPieces)if(p->collision)sdk->releaseConvexMesh(*p->collision);glassCache.release(sdk);legacy.releaseMeshes(sdk);if(glassRabbitCollision)sdk->releaseTriangleMesh(*glassRabbitCollision);if(rabbitCollision)sdk->releaseTriangleMesh(*rabbitCollision);delete sdk; }
    }
};

struct Settings { int capacity = 12000, threads = 8, steps = 240, warmup = 120,level=2; bool exact = true, paused = false, emitter = true;SceneKind scene=SceneKind::Tank; } settings;
Physics physics;
struct SimulationWorker {
    std::thread thread;std::mutex mutex;std::condition_variable cv;
    std::atomic<bool> active{false};std::atomic<unsigned> completed{0};
    bool quit=false,requested=false,emit=true;float stepSeconds=1.f/60;unsigned short controlWord=0;unsigned mxcsr=0;std::exception_ptr failure;
    watergun::Shot shot;
    HANDLE ready=nullptr;
    bool busy()const{return active.load(std::memory_order_acquire);}
    static void applyFloatingPoint(unsigned short cw,unsigned csr){(void)cw;_mm_setcsr(csr);}
    void start(){
        require(!thread.joinable(),"Physics worker already started.");quit=false;requested=false;failure=nullptr;
        ready=CreateEventA(nullptr,FALSE,FALSE,nullptr);require(ready!=nullptr,"Cannot create physics completion event.");
        thread=std::thread([this]{
            for(;;){std::unique_lock<std::mutex> lock(mutex);cv.wait(lock,[this]{return quit || requested;});if(quit)break;
                bool emission=emit;float seconds=stepSeconds;watergun::Shot input=shot;unsigned short cw=controlWord;unsigned csr=mxcsr;requested=false;lock.unlock();
                try{applyFloatingPoint(cw,csr);physics.step(emission,input,seconds);}catch(...){std::lock_guard<std::mutex> guard(mutex);failure=std::current_exception();}
                {std::lock_guard<std::mutex> guard(mutex);completed.fetch_add(1,std::memory_order_release);active.store(false,std::memory_order_release);}
                SetEvent(ready);cv.notify_all();
            }
        });
    }
    void request(bool emission,const watergun::Shot& input={},float seconds=1.f/60){
        std::lock_guard<std::mutex> lock(mutex);require(!busy() && thread.joinable(),"Physics step already in progress.");
        emit=emission;shot=input;stepSeconds=seconds;controlWord=0;mxcsr=_mm_getcsr();active.store(true,std::memory_order_release);requested=true;cv.notify_one();
    }
    void wait(){if(!thread.joinable())return;std::unique_lock<std::mutex> lock(mutex);cv.wait(lock,[this]{return !busy();});if(failure)std::rethrow_exception(failure);}
    void check(){if(busy())return;std::lock_guard<std::mutex> lock(mutex);if(failure)std::rethrow_exception(failure);}
    void stop()noexcept{if(thread.joinable()){try{wait();}catch(...){} {std::lock_guard<std::mutex> lock(mutex);quit=true;cv.notify_one();}thread.join();}
        if(ready){CloseHandle(ready);ready=nullptr;}}
    ~SimulationWorker(){stop();}
} simulationWorker;
struct SimulationDispatchStats {unsigned serial=0,asynchronous=0;DWORD serialThread=0;} simulationDispatchStats;
// Off models a traditional serial game loop. The worker can stay asleep so
// switching back to Exact does not create threads or reset the live scene.
// Steps keep an even cadence. Up to one late step is made up so timing jitter
// averages out; anything older is dropped, or a slowdown would replay as a speed-up.
inline double scheduleNextStep(double scheduled,double current,double step=1000.0/60){return std::max(scheduled+step,current-step);}
StepRate stepRate;int forcedStepHertz=0;void carryBodies(float seconds);
// Off and Exact keep the fixed step so their results stay identical.
inline double physicsHertz(){return forcedStepHertz?double(forcedStepHertz):settings.level>=2?stepRate.hertz():60.0;}
inline float physicsStepSeconds(){return forcedStepHertz==120?1.f/120:forcedStepHertz==30?1.f/30:forcedStepHertz==60 || settings.level<2?1.f/60:stepRate.seconds();}
void dispatchSimulation(bool asynchronous,bool emission,const watergun::Shot& input={},float seconds=1.f/60){
    if(asynchronous){simulationWorker.request(emission,input,seconds);++simulationDispatchStats.asynchronous;}
    else{simulationWorker.wait();physics.step(emission,input,seconds);++simulationDispatchStats.serial;simulationDispatchStats.serialThread=GetCurrentThreadId();
        require(physics.ctl->enabled || (!physics.parallelThisStep && physics.ctl->threads==1),"Legacy Off dispatched physics helpers.");}
}
struct RenderState {
    uint64_t revision=~uint64_t(0);SceneKind activeScene=SceneKind::Tank;
    std::vector<Particle> particles;std::vector<Box> boxes;
    unsigned count=0,simulatedCount=0,sourceBoxCount=0,storedWater=0,storedBodies=0,stepNumber=0,historyCount=0,parallelThisStep=0,helpersThisStep=0,tasksThisStep=0;
    double smoothedMS=0,lastMS=0,simulatedSeconds=0;std::array<float,240> history{};std::array<unsigned char,240> historyFlags{};
    shooter::Stats combat;std::vector<shooter::Effect> effects;std::vector<IceSpark> iceSparks;
    std::array<demos::State,demos::Count> stations{};std::vector<DebrisRock> rocks;double captureTime=0,captureMS=0;float stepSeconds=1.f/60;PhVec3 muzzleOrigin{0,0,0};
    unsigned brokenGlass=0;bool houseTankAwake=false;std::vector<workshop::Puff> shopPuffs;
    struct Cloth {unsigned object;std::vector<PhVec3> positions,normals;};std::vector<Cloth> curtains;
    void capture(bool force=false){
        if(simulationWorker.busy())return;const double captureStart=now();
        if(!force && revision==physics.renderRevision() && historyCount==physics.historyCount && sourceBoxCount==physics.boxes.size())return;
        revision=physics.renderRevision();activeScene=physics.activeScene;count=physics.count;simulatedCount=physics.count;stepNumber=physics.stepNumber;sourceBoxCount=unsigned(physics.boxes.size());storedWater=physics.vacuumStoredWater;storedBodies=0;
        particles.assign(physics.particles.begin(),physics.particles.begin()+count);boxes.clear();for(const auto& b:physics.boxes)if(!b.vacuumStored)boxes.push_back(b);else ++storedBodies;
        bool recentNozzle=physics.hasNozzleWater && physics.gameplayStep-physics.lastNozzleStep<60;
        for(auto& p:particles){p.visualScale=1;p.visualStretch=0;p.visualFollow=0;if(p.id>=physics.waterBirth.size())continue;
            if(physics.hasChilledWater && physics.waterBirth[p.id]){auto it=physics.water.find(physics.waterBirth[p.id]);if(it!=physics.water.end())p.frost=it->second.frost;}
            unsigned birth=physics.nozzleBirthStep[p.id];if(recentNozzle && birth && physics.gameplayStep+1-birth<60){unsigned age=physics.gameplayStep+1-birth;
                p.visualStretch=std::max(0.f,1.f-float(age)/12.f);const unsigned char shift=physics.nozzleRenderShift[p.id];
                // Gun water fans from the barrel as it is now, so the stream's start stays on the gun.
                const PhVec3 origin=shift==2?physics.barrelPoint:shift?physics.nozzleRenderOrigin[p.id]:physics.nozzleBirthPosition[p.id];
                if(shift && age<12){float t=float(age)/12.f;p.position=origin+(p.position-origin)*t;if(shift==2)p.visualFollow=1-t;}
                p.visualScale=.05f+.95f*std::clamp((p.position-origin).magnitude()/3.f,0.f,1.f);}
            unsigned touched=physics.vacuumTouched[p.id];if(touched && physics.stepNumber>=touched && physics.stepNumber-touched<15){float t=float(physics.stepNumber-touched)/15.f;
                p.visualScale=std::min(p.visualScale,physics.vacuumParticleScale[p.id]+(1-physics.vacuumParticleScale[p.id])*t);}}
        for(const auto& entry:physics.water)if(entry.second.asleep && !entry.second.vacuumStored){auto p=entry.second.particle;p.visualScale=1;p.visualStretch=0;p.id=0x80000000u|unsigned(entry.first);particles.push_back(p);}
        for(size_t i=physics.houseWaterCursor;i<physics.houseWater.size();++i)particles.push_back(physics.houseWater[i]);
        count=unsigned(particles.size());
        for(auto& box:boxes){box.renderPose=box.actor->getGlobalPose();if(box.vacuumReleaseAge>=0 && box.vacuumReleaseAge<.3f){float t=box.vacuumReleaseAge/.3f;box.renderPose.t=box.vacuumReleaseOrigin+(box.renderPose.t-box.vacuumReleaseOrigin)*t;}
            box.stepPose=box.renderPose;box.moving=physics.executionLevel>=2 && box.dynamic && box.vacuumReleaseAge<0 && !box.actor->isSleeping();if(box.moving){box.drift=box.actor->getLinearVelocity();box.turn=box.actor->getAngularVelocity();}}
        simulatedSeconds=physics.simulatedSeconds;history=physics.history;historyFlags=physics.historyFlags;historyCount=physics.historyCount;smoothedMS=physics.smoothedMS;lastMS=physics.lastMS;
        parallelThisStep=physics.parallelThisStep;helpersThisStep=physics.helpersThisStep;tasksThisStep=physics.tasksThisStep;
        combat=physics.combat;effects=physics.effects;iceSparks=physics.iceSparks;
        stations=physics.stations;rocks=physics.debrisRocks;captureTime=now();captureMS=captureTime-captureStart;stepSeconds=physics.lastStepSeconds;muzzleOrigin=physics.muzzleOrigin;
        brokenGlass=physics.brokenGlass;houseTankAwake=physics.houseTankAwake;shopPuffs=physics.shopPuffs;
        curtains.clear();for(const auto& c:physics.curtains)curtains.push_back({c->object,c->positions,c->normals});
    }
    uint64_t renderRevision()const{return revision;}
} renderState;
std::string notice = "[MMB] orbit  [Shift]+[MMB] pan  [Ctrl]+[MMB] or [Wheel] zoom";

struct Benchmark {
    bool running = false;
    int pass = 0, step = 0, capacity = 0, threads = 0;
    Settings saved;
    std::array<std::vector<double>, 4> timings;
    std::array<unsigned, 4> parallel{};
    std::array<std::vector<uint64_t>, 4> states;
    FILE* csv = nullptr;
    std::string directory;
    bool exactPass() const { return pass == 1 || pass == 2; } // ABBA order
    void begin() {
        require(!running, "Benchmark already running.");
        saved = settings; capacity = settings.capacity; threads = settings.threads;
        SYSTEMTIME time; GetLocalTime(&time); char name[160];
        sprintf(name, "results\\%04d%02d%02d-%02d%02d%02d-%lu-%lu", time.wYear, time.wMonth, time.wDay,
            time.wHour, time.wMinute, time.wSecond, GetCurrentProcessId(), GetTickCount());
        CreateDirectoryA("results", nullptr); require(CreateDirectoryA(name, nullptr) != 0, "Cannot create benchmark result directory.");
        directory = name;
        csv = fopen((directory + "\\steps.csv").c_str(), "w"); require(csv != nullptr, "Cannot write benchmark CSV.");
        fprintf(csv, "pass,mode,threads,step,particles,physics_ms,parallel_collision_calls,helpers_last_collision,tasks_last_collision,state_hash\n");
        for (int i = 0; i < 4; ++i) { timings[i].clear(); states[i].clear(); parallel[i] = 0; }
        pass = step = 0; running = true; startPass();
    }
    void startPass() {
        physics.mode(exactPass(), threads); physics.reset(capacity,saved.scene); step = 0;
    }
    void restore() { settings = saved; physics.mode(settings.exact, settings.threads);physics.executionLevel=settings.level; physics.reset(settings.capacity,settings.scene); }
    void cancel() {
        if (!running) return;
        if (csv) { fclose(csv); csv = nullptr; }
        running = false; restore(); notice = "Benchmark cancelled. Partial CSV kept in results.";
    }
    double mean(int p) const { double total = 0; for (double v : timings[p]) total += v; return total / std::max<size_t>(1, timings[p].size()); }
    static double median(std::vector<double> values) {
        std::sort(values.begin(), values.end()); size_t n = values.size();
        return n ? (values[(n - 1) / 2] + values[n / 2]) * 0.5 : 0;
    }
    void finish() {
        fclose(csv); csv = nullptr;
        bool repeatable = states[0] == states[3] && states[1] == states[2];
        bool matching = repeatable && states[0] == states[1];
        double off = (mean(0) + mean(3)) * 0.5, exact = (mean(1) + mean(2)) * 0.5;
        std::vector<double> offSamples = timings[0], exactSamples = timings[1];
        offSamples.insert(offSamples.end(), timings[3].begin(), timings[3].end());
        exactSamples.insert(exactSamples.end(), timings[2].begin(), timings[2].end());
        FILE* summary = fopen((directory + "\\summary.json").c_str(), "w"); require(summary != nullptr, "Cannot write benchmark summary.");
        fprintf(summary, "{\n  \"scene\": \"%s\",\n  \"runtime\": \"Jolt CPU\",\n"
            "  \"order\": [\"Off\", \"Exact\", \"Exact\", \"Off\"],\n  \"particle_capacity\": %d,\n  \"threads\": %d,\n"
            "  \"fixed_dt\": %.9f,\n  \"warmup_steps_per_pass\": %d,\n  \"measured_steps_per_pass\": %d,\n"
            "  \"off_mean_ms\": %.6f,\n  \"exact_mean_ms\": %.6f,\n  \"off_median_ms\": %.6f,\n  \"exact_median_ms\": %.6f,\n"
            "  \"speedup\": %.6f,\n  \"exact_parallel_collision_calls\": %u,\n  \"off_parallel_collision_calls\": %u,\n"
            "  \"repeated_runs_match\": %s,\n  \"off_exact_state_match\": %s,\n"
            "  \"state_scope\": \"Every step: particle id/position/velocity; moving actor pose/linear velocity. Public output only, not internal solver state.\"\n}\n",
            sceneName(saved.scene),capacity, threads, dt, settings.warmup, settings.steps, off, exact, median(offSamples), median(exactSamples),
            off / exact, parallel[1] + parallel[2], parallel[0] + parallel[3], repeatable ? "true" : "false", matching ? "true" : "false");
        fclose(summary);
        char result[256]; sprintf(result, "A/B: %.2f ms Off / %.2f ms Exact = %.2fx. State: %s.", off, exact, off / exact, matching ? "matches" : "differs; inspect results");
        notice = result;
        if (logFile) { fprintf(logFile, "%s\nResults: %s\n", result, directory.c_str()); fflush(logFile); }
        running = false; restore();
    }
    void tick() {
        physics.step(true);
        uint64_t state = physics.hash(); states[pass].push_back(state);
        if (step >= settings.warmup) {
            timings[pass].push_back(physics.lastMS); parallel[pass] += physics.parallelThisStep;
            fprintf(csv, "%d,%s,%d,%d,%u,%.6f,%u,%u,%u,%016llx\n", pass + 1, exactPass() ? "Exact" : "Off", exactPass()?threads:1,
                step - settings.warmup, physics.count, physics.lastMS, physics.parallelThisStep, physics.helpersThisStep, physics.tasksThisStep,
                (unsigned long long)state);
        }
        if (++step >= settings.warmup + settings.steps) { if (++pass == 4) finish(); else startPass(); }
    }
    ~Benchmark() { if (csv) fclose(csv); }
} benchmark;

// Compatibility OpenGL with optional shader-based water; no third-party GUI DLL.
#include "water_renderer.h"
water::Renderer waterRenderer;
WeaponMesh weaponMesh;
AnimatedWeapon animatedWeapon;WeaponAnimation weaponAnimation;
struct Graphics {bool surface=true,reference=true,foam=true,warm=false,bloom=true,hud=true;} graphics;
// Graphics: four presets, plus resolution and shadows adjustable separately.
struct QualityPreset {const char* name;water::Quality q;float anisotropy;int resolution,shadows;};
constexpr int qualityCount=6;
const QualityPreset qualityPresets[qualityCount]={
    {"Very low",{.5f,false,false,1024,1,1,4,1,1,false,false},1.f,50,1},
    {"Low",{.65f,false,false,1024,1,1,3,2,1,false,false},2.f,65,2},
    {"Medium",{.85f,false,false,1024,1,9,2,2,1,false,true},4.f,85,3},
    {"High",{1.f,false,false,2048,1,9,2,3,1,true,true},8.f,100,4},
    // Potato and Retro: Very low water and textures at a much lower resolution, no shadows.
    {"Potato",{.5f,false,false,1024,1,1,4,1,1,false,false},1.f,25,0},
    {"Retro",{.5f,false,false,1024,1,1,4,1,1,false,false},1.f,10,0}};
// Shadow steps: off, blob discs, then a shadow map (with water) at 25%, 50% and 100% of 2048.
const char* const shadowNames[5]={"Off","V.low","Low","Med","High"};
int qualityLevel=3,resolutionPercent=100,shadowLevel=4,qualityOverride=-1,renderCap=renderFPSLimit;
constexpr int renderCaps[]={30,60,120,144,240,0};
int renderCapIndex(){for(int i=0;i<int(sizeof(renderCaps)/sizeof(renderCaps[0]));++i)if(renderCaps[i]==renderCap)return i;return 4;}
void applyGraphics(bool save=false){
    const auto& preset=qualityPresets[qualityLevel];water::Quality q=preset.q;const int sides[5]={0,0,512,1024,2048};
    q.scale=float(resolutionPercent)/100.f;q.shadows=q.shadowFluid=shadowLevel>=2;q.blobs=shadowLevel==1;q.shadowSide=shadowLevel>=2?sides[shadowLevel]:1024;
    q.shadowTaps=9;q.shadowInterval=1;waterRenderer.quality=q;
    physics.legacy.anisotropy=preset.anisotropy;
    if(!physics.legacy.textures.empty()){const char* extensions=(const char*)glGetString(GL_EXTENSIONS);
        if(extensions && strstr(extensions,"GL_EXT_texture_filter_anisotropic")){for(GLuint t:physics.legacy.textures){if(!t)continue;glBindTexture(GL_TEXTURE_2D,t);glTexParameterf(GL_TEXTURE_2D,0x84FE,preset.anisotropy);}glBindTexture(GL_TEXTURE_2D,0);}}
    if(save){FILE* f=fopen("graphics-quality.txt","w");if(f){fprintf(f,"%d %d %d %d",qualityLevel,resolutionPercent,shadowLevel,renderCap);fclose(f);}}
}
void applyQuality(int level,bool save=false){
    qualityLevel=std::clamp(level,0,qualityCount-1);resolutionPercent=qualityPresets[qualityLevel].resolution;shadowLevel=qualityPresets[qualityLevel].shadows;applyGraphics(save);
}
// The saved choice (preset, resolution %, shadow step); Medium when nothing is saved.
void loadGraphics(){
    applyQuality(2);FILE* f=fopen("graphics-quality.txt","r");if(!f)return;int a=-1,r=0,s=0,cap=renderFPSLimit;int n=fscanf(f,"%d %d %d %d",&a,&r,&s,&cap);fclose(f);
    if(n>=1 && a>=0 && a<qualityCount){applyQuality(a);if(n>=3){resolutionPercent=std::clamp(r,10,100);shadowLevel=std::clamp(s,0,4);if(n==4 && std::find(std::begin(renderCaps),std::end(renderCaps),cap)!=std::end(renderCaps))renderCap=cap;applyGraphics();}}
}
HWND window; HDC dc; HGLRC context;
HWND embeddedParent=nullptr;
// Full screen is a borderless window over the whole monitor the game is on, so it switches instantly and keeps the desktop resolution. F11 toggles it.
bool fullscreen=false,startFullscreen=false;WINDOWPLACEMENT windowedPlacement{sizeof(WINDOWPLACEMENT)};
// A game playing in the panel's tab steps out of it: it becomes a top-level window over the monitor, marked so the
// panel leaves its size alone, and F11 again docks it back into the tab at the tab's size.
void setEmbeddedFullscreen(bool on){
    LONG style=GetWindowLong(window,GWL_STYLE);
    if(on){MONITORINFO monitor{sizeof(MONITORINFO)};if(!GetMonitorInfo(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor))return;
        SetPropA(window,"UnhobbleXPlaygroundFullscreen",(HANDLE)1);SetParent(window,nullptr);SetWindowLong(window,GWL_STYLE,(style&~LONG(WS_CHILD))|LONG(WS_POPUP));
        SetWindowPos(window,HWND_TOP,monitor.rcMonitor.left,monitor.rcMonitor.top,monitor.rcMonitor.right-monitor.rcMonitor.left,monitor.rcMonitor.bottom-monitor.rcMonitor.top,SWP_FRAMECHANGED|SWP_SHOWWINDOW);
        SetForegroundWindow(window);SetFocus(window);}
    else{if(!IsWindow(embeddedParent))return;SetWindowLong(window,GWL_STYLE,(style&~LONG(WS_POPUP))|LONG(WS_CHILD));SetParent(window,embeddedParent);
        RECT r;GetClientRect(embeddedParent,&r);SetWindowPos(window,nullptr,0,0,std::max(1L,r.right),std::max(1L,r.bottom),SWP_NOZORDER|SWP_FRAMECHANGED|SWP_SHOWWINDOW);
        RemovePropA(window,"UnhobbleXPlaygroundFullscreen");SetForegroundWindow(GetAncestor(embeddedParent,GA_ROOT));SetFocus(window);}
    fullscreen=on;
}
void setFullscreen(bool on){
    if(!window || on==fullscreen)return;
    if(embeddedParent){setEmbeddedFullscreen(on);return;}
    LONG style=GetWindowLong(window,GWL_STYLE);
    if(on){MONITORINFO monitor{sizeof(MONITORINFO)};GetWindowPlacement(window,&windowedPlacement);
        if(!GetMonitorInfo(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor))return;
        SetWindowLong(window,GWL_STYLE,style&~LONG(WS_OVERLAPPEDWINDOW));
        SetWindowPos(window,HWND_TOP,monitor.rcMonitor.left,monitor.rcMonitor.top,monitor.rcMonitor.right-monitor.rcMonitor.left,monitor.rcMonitor.bottom-monitor.rcMonitor.top,SWP_NOOWNERZORDER|SWP_FRAMECHANGED);}
    else{SetWindowLong(window,GWL_STYLE,style|WS_OVERLAPPEDWINDOW);SetWindowPlacement(window,&windowedPlacement);
        SetWindowPos(window,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOOWNERZORDER|SWP_FRAMECHANGED);}
    fullscreen=on;
}
GLuint fonts[3]{}, particleTexture;
GLuint rabbitDisplayList=0;
int width = 1280, height = 800, mouseX = 0, mouseY = 0;
float yaw = 0.65f, pitch = 0.55f, distance = 26;
PhVec3 cameraTarget(0,2,0);
float cameraRoll=0;
bool orthographic=false;
watergun::Player player;
bool gunMode=false,mouseGrabbed=false,rawMouseReady=false,interactiveSession=false,scriptedGun=false;
bool shooterApp=false;
bool legacyFly=false,flyUp=false,flyDown=false;
bool flightCancel=false;MeCarpetPolicy maxFlightGesture;
bool menuPreview=false;
watergun::Ammo selectedAmmo=watergun::Ammo::Ball;bool grenadePending=false,usePending=false;
unsigned gravityBomb=0;int wheelNotches=0; // the bomb G and the grenade ammo throw (shooter::Bomb); wheel steps are counted in whole notches
std::array<float,size_t(watergun::Ammo::Count)> ammoStrength{1,1,1,1,1,1};
float hitMarker=0,weaponKick=0;
unsigned displayedShots=0,displayedHits=0,displayedBlowBursts=0;
bool dragging = false, minimized = false, preview = false;
bool hostCaptureRequested=false;
double frameMS = 16.667;
std::string captureName="preview.bmp";
uint64_t captureSceneHash=0;
bool highResolutionWait=false;
struct FrameWaiter {
    HANDLE timer=nullptr;
    FrameWaiter(){timer=CreateWaitableTimerExW(nullptr,nullptr,0x00000002,TIMER_ALL_ACCESS);highResolutionWait=timer!=nullptr;
        if(!timer)timer=CreateWaitableTimerW(nullptr,FALSE,nullptr);}
    void wait(double deadline,HANDLE completed){
        double delay=deadline-now();if(delay<=0)return;
        if(!timer){Sleep(1);return;}
        LARGE_INTEGER due;due.QuadPart=-std::max<LONGLONG>(1,LONGLONG(delay*10000));
        if(!SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE)){Sleep(1);return;}
        HANDLE handles[2]={timer,completed};MsgWaitForMultipleObjectsEx(completed?2:1,handles,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }
    ~FrameWaiter(){if(timer)CloseHandle(timer);}
};
struct FrameProfile {
    int seconds=0;bool rockCost=false;double start=0,lastFrame=0,simulated=0;unsigned frames=0;
    SimulationDispatchStats initialDispatch{};
    std::vector<double> frameTimes,physicsTimes,renderTimes,gpuTimes;
    void begin(){start=lastFrame=now();initialDispatch=simulationDispatchStats;}
    unsigned tierSteps[3]={};
    void physicsStep(double ms,double duration){if(seconds){physicsTimes.push_back(ms);simulated+=duration;++tierSteps[duration<.012?0:duration<.024?1:2];}}
    void frame(double cpu){if(!seconds)return;double t=now();frameTimes.push_back(t-lastFrame);lastFrame=t;++frames;renderTimes.push_back(cpu);
        if(waterRenderer.gpuMS>=0)gpuTimes.push_back(waterRenderer.gpuMS);}
    static double mean(const std::vector<double>& v){double sum=0;for(double x:v)sum+=x;return v.empty()?0:sum/v.size();}
    static double percentile(std::vector<double> v,double q){if(v.empty())return 0;std::sort(v.begin(),v.end());return v[size_t(std::ceil((v.size()-1)*q))];}
    void finish(){
        if(!seconds)return;glFinish();double elapsed=now()-start;
        if(logFile && physics.timedSteps){const double* s=physics.timingSums;const double n=physics.timedSteps;
            fprintf(logFile,"Step parts (ms): total %.3f, cloth %.3f, rigid %.3f, water neighbours %.3f, density passes %.3f, collision rays %.3f, body impulses %.3f, smoothing %.3f, water on cloth %.3f, game logic %.3f; %.0f live water.\n",
                s[9]/n,s[0]/n,s[1]/n,s[2]/n,s[3]/n,s[4]/n,s[5]/n,s[6]/n,s[7]/n,s[8]/n,physics.timedWater/n);const double* g=physics.logicSums;
            fprintf(logFile,"Game logic parts (ms): water upkeep %.3f, combat %.3f, glass and stations %.3f, curtains %.3f, zero-g %.3f, hurricane %.3f, emission and house %.3f, water sync %.3f, ice and contacts %.3f, deep floor and drain %.3f, rocks %.3f.\n",
                g[0]/n,g[1]/n,g[2]/n,g[3]/n,g[4]/n,g[5]/n,g[6]/n,g[7]/n,g[8]/n,g[9]/n,g[10]/n);fflush(logFile);}
        if(logFile){fprintf(logFile,"Physics rate steps: %u at 120 Hz, %u at 60 Hz, %u at 30 Hz.\n",tierSteps[0],tierSteps[1],tierSteps[2]);fflush(logFile);}
        CreateDirectoryA("results",nullptr);char path[180];sprintf(path,"results\\profile-%lu-%lu.json",GetTickCount(),GetCurrentProcessId());
        FILE* file=fopen(path,"w");require(file!=nullptr,"Cannot write live-frame profile.");
        fprintf(file,"{\n  \"scene\": \"%s\",\n  \"particle_capacity\": %d,\n  \"live_particles\": %u,\n  \"threads\": %d,\n  \"exact\": %s,\n"
            "  \"elapsed_seconds\": %.6f,\n  \"frames\": %u,\n  \"mean_fps\": %.6f,\n  \"p95_frame_ms\": %.6f,\n  \"p99_frame_ms\": %.6f,\n"
            "  \"physics_steps\": %u,\n  \"physics_hz\": %.6f,\n  \"simulation_realtime_ratio\": %.6f,\n"
            "  \"mean_physics_ms\": %.6f,\n  \"p95_physics_ms\": %.6f,\n  \"mean_render_cpu_ms\": %.6f,\n  \"mean_gpu_scene_ms\": %.6f,\n"
            "  \"asynchronous_cpu_physics\": %s,\n  \"high_resolution_wait\": %s,\n  \"cached_rabbit_geometry\": %s,\n  \"water_gun\": %s,\n"
            "  \"selected_thread_limit\": %d,\n  \"serial_main_thread_steps\": %u,\n  \"background_steps\": %u,\n"
            "  \"rigid_solver_sse_disabled\": true,\n  \"fluid_math\": \"original BL2 SSE/x87 kernels\",\n"
            "  \"shooter\": %s,\n  \"ammo\": \"%s\",\n  \"rigid_bodies\": %u,\n  \"shots\": %u,\n  \"score\": %u,\n"
            "  \"demo_tank_running\": %s,\n  \"demo_rabbit_running\": %s,\n  \"demo_tank_emitted\": %u,\n  \"demo_rabbit_emitted\": %u,\n"
            "  \"house_tank_awake\": %s,\n  \"dormant_house_water\": %u,\n  \"released_house_water\": %u,\n"
            "  \"gravity_scene_units\": %.6f,\n  \"vacuum_seconds\": %.3f,\n  \"retired_glass_shards\": %u,\n"
            "  \"render_fps_limit\": %d,\n  \"mode_level\": %d,\n  \"water_limit\": %u,\n  \"active_water\": %u,\n  \"sleeping_water\": %u,\n  \"water_retired\": %u,\n  \"water_woken\": %u,\n  \"implosion_blasts\": %u,\n  \"smoothed_total_cpu_step_ms\": %.6f,\n"
            "  \"broken_glass_mask\": %u,\n  \"live_glass_shards\": %u,\n",
            sceneName(physics.activeScene),settings.capacity,unsigned(physics.water.size()),settings.exact?settings.threads:1,settings.exact?"true":"false",elapsed/1000,frames,
            frames*1000/elapsed,percentile(frameTimes,.95),percentile(frameTimes,.99),unsigned(physicsTimes.size()),physicsTimes.size()*1000/elapsed,
            simulated*1000/elapsed,mean(physicsTimes),percentile(physicsTimes,.95),mean(renderTimes),mean(gpuTimes),
            simulationDispatchStats.asynchronous>initialDispatch.asynchronous?"true":"false",highResolutionWait?"true":"false",rabbitDisplayList?"true":"false",gunMode?"true":"false",
            settings.threads,simulationDispatchStats.serial-initialDispatch.serial,simulationDispatchStats.asynchronous-initialDispatch.asynchronous,
            shooterApp?"true":"false",watergun::ammoName(selectedAmmo),unsigned(physics.boxes.size()),physics.combat.shots,physics.combat.score,
            physics.stations[0].running?"true":"false",physics.stations[1].running?"true":"false",physics.stations[0].emitted,physics.stations[1].emitted,
            physics.houseTankAwake?"true":"false",unsigned(physics.houseWater.size())-physics.houseWaterCursor,physics.houseWaterCursor,worldGravity,shooter::vacuumDuration,physics.glassShardsRetired,renderCap,settings.level,physics.waterLimit(),physics.count,physics.sleepingWater(),physics.waterRetired,physics.waterWoken,physics.implosionBlasts,physics.totalStepMS,physics.brokenGlass,
            unsigned(std::count_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::GlassShard;})));
        {const double n=std::max(1u,physics.timedSteps);const double* s=physics.timingSums;const double* g=physics.logicSums;
            fprintf(file,"  \"state_hash\": \"%016llx\",\n  \"water_created\": %llu,\n  \"waterfall_drained\": %u,\n  \"mean_live_water\": %.1f,\n  \"step_parts_ms\": {\"total\": %.4f, \"cloth\": %.4f, \"rigid\": %.4f, \"water_neighbours\": %.4f, \"density_passes\": %.4f, \"collision_rays\": %.4f, \"body_impulses\": %.4f, \"smoothing\": %.4f, \"water_on_cloth\": %.4f, \"game_logic\": %.4f},\n",
                (unsigned long long)physics.hash(),(unsigned long long)physics.waterSequence,physics.waterfallDrained,physics.timedWater/n,s[9]/n,s[0]/n,s[1]/n,s[2]/n,s[3]/n,s[4]/n,s[5]/n,s[6]/n,s[7]/n,s[8]/n);
            fprintf(file,"  \"game_logic_parts_ms\": {\"water_upkeep\": %.4f, \"combat\": %.4f, \"glass_and_stations\": %.4f, \"curtains\": %.4f, \"zero_g\": %.4f, \"hurricane\": %.4f, \"emission_and_house\": %.4f, \"water_sync\": %.4f, \"ice_and_contacts\": %.4f, \"deep_floor_and_drain\": %.4f, \"rocks\": %.4f}\n}\n",
                g[0]/n,g[1]/n,g[2]/n,g[3]/n,g[4]/n,g[5]/n,g[6]/n,g[7]/n,g[8]/n,g[9]/n,g[10]/n);}
        fclose(file);if(logFile){fprintf(logFile,"Live frame profile: %.1f FPS, %.1f physics Hz, CPU step %.2f ms, render CPU %.2f ms, GPU %.2f ms; %s\n",
            frames*1000/elapsed,physicsTimes.size()*1000/elapsed,mean(physicsTimes),mean(renderTimes),mean(gpuTimes),path);fflush(logFile);}if(rockCost && logFile){fprintf(logFile,"Rock step: %.3f ms mean over %u steps, %u live rocks.%c",physics.rockSteps?physics.rockMS/physics.rockSteps:0,physics.rockSteps,physics.rockCount(),10);fflush(logFile);}
    }
} frameProfile;
struct Color { float r, g, b; };
const Color ink{.922f,.933f,.949f},muted{.588f,.612f,.651f},cyan{.275f,.784f,.471f},amber{.922f,.745f,.275f};
void color(Color c, float alpha = 1) { glColor4f(c.r, c.g, c.b, alpha); }
#include "integrated_overlay.inl"
void rect(float x, float y, float w, float h, Color c, float alpha = 1) {
    color(c, alpha); glBegin(GL_QUADS); glVertex2f(x,y); glVertex2f(x+w,y); glVertex2f(x+w,y+h); glVertex2f(x,y+h); glEnd();
}
void text(float x, float y, const std::string& value, Color c = ink, int font = 0) {
    integratedOverlay.text(x,y,value,c,font);
}
struct Button { int id; float x, y, w, h; bool enabled; };
std::vector<Button> buttons;
std::vector<unsigned char> lastCapture;
void captureFrame() {
    size_t stride = (size_t(width)*3+3)&~size_t(3);
    std::vector<unsigned char> pixels(stride*height);
    glReadBuffer(GL_BACK); glPixelStorei(GL_PACK_ALIGNMENT,4); glFinish();
    glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());lastCapture=pixels;
    require(glGetError()==GL_NO_ERROR,"Cannot capture OpenGL frame.");
    for(int y=0;y<height;++y)for(int x=0;x<width;++x)std::swap(pixels[size_t(y)*stride+x*3],pixels[size_t(y)*stride+x*3+2]);
    captureSceneHash=14695981039346656037ull;
    for(int y=220;y<std::min(600,height);++y)for(int x=200;x<std::min(800,width-330);++x)for(int c=0;c<3;++c){
        captureSceneHash^=pixels[size_t(height-1-y)*stride+x*3+c];captureSceneHash*=1099511628211ull;}
    BITMAPFILEHEADER header{}; header.bfType=0x4d42;header.bfOffBits=sizeof header+sizeof(BITMAPINFOHEADER);
    header.bfSize=header.bfOffBits+(DWORD)pixels.size();
    BITMAPINFOHEADER info{};info.biSize=sizeof info;info.biWidth=width;info.biHeight=height;info.biPlanes=1;info.biBitCount=24;info.biSizeImage=(DWORD)pixels.size();
    FILE* file=fopen(captureName.c_str(),"wb");require(file!=nullptr,"Cannot write graphics preview.");
    bool ok=fwrite(&header,sizeof header,1,file)==1 && fwrite(&info,sizeof info,1,file)==1 && fwrite(pixels.data(),pixels.size(),1,file)==1;
    fclose(file);require(ok,"Cannot finish preview.bmp.");
}
void button(int id, float x, float y, float w, const std::string& label, bool active = false, bool enabled = true, bool primary = false) {
    bool hover = mouseX >= x && mouseX < x+w && mouseY >= y && mouseY < y+34;
    Color accent=id==1?Color{.922f,.353f,.314f}:cyan;
    if (primary) rect(x,y,w,34,hover&&enabled?Color{.36f,.85f,.56f}:accent);
    else rect(x,y,w,34,active?(id==1?Color{.30f,.14f,.14f}:Color{.13f,.27f,.18f}):hover&&enabled?Color{.18f,.20f,.23f}:Color{.115f,.125f,.145f});
    // selected = a full border in the accent colour (no edge strip)
    if (primary) glColor3f(accent.r,accent.g,accent.b); else if (active) glColor3f(accent.r*.8f,accent.g*.8f,accent.b*.8f); else glColor3f(.235f,.251f,.282f);
    glBegin(GL_LINE_LOOP);glVertex2f(x,y);glVertex2f(x+w,y);glVertex2f(x+w,y+34);glVertex2f(x,y+34);glEnd();
    text(x+12,y+7,label, !enabled ? muted : primary ? Color{.05f,.07f,.09f} : active ? accent : ink);
    buttons.push_back({id,x,y,w,34,enabled});
}
void boxMesh(PhVec3 half,Color c,float alpha=1) {
    glPushMatrix(); glScalef(half.x,half.y,half.z);color(c,alpha);
    const float vertices[8][3] = {{-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1},{-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1}};
    const int faces[6][4] = {{0,3,2,1},{4,5,6,7},{0,4,7,3},{1,2,6,5},{3,7,6,2},{0,1,5,4}};
    const float normals[6][3] = {{0,0,-1},{0,0,1},{-1,0,0},{1,0,0},{0,1,0},{0,-1,0}};
    glBegin(GL_QUADS);
    for (int f = 0; f < 6; ++f) { glNormal3fv(normals[f]); for (int i : faces[f]) glVertex3fv(vertices[i]); }
    glEnd(); glPopMatrix();
}
void cube(const Box& box, Color c,float alpha=1) {
    float matrix[16];box.renderPose.getColumnMajor44(matrix);
    glPushMatrix();glMultMatrixf(matrix);boxMesh(box.half,c,alpha);glPopMatrix();
}
bool beginVacuumScale(const Box& box){if(box.vacuumScale>=.999f)return false;glPushMatrix();const PhVec3& p=box.renderPose.t;
    glTranslatef(p.x,p.y,p.z);glScalef(box.vacuumScale,box.vacuumScale,box.vacuumScale);glTranslatef(-p.x,-p.y,-p.z);return true;}
void endVacuumScale(bool scaled){if(scaled)glPopMatrix();}
void decoration(PhVec3 position,PhVec3 half,Color c){glPushMatrix();glTranslatef(position.x,position.y,position.z);boxMesh(half,c);glPopMatrix();}
void particlesView(PhVec3 right,PhVec3 up) {
    glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,particleTexture);glEnable(GL_ALPHA_TEST);glAlphaFunc(GL_GREATER,0.08f);
    glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    PhVec3 r=right*0.103f,u=up*0.103f;glBegin(GL_QUADS);
    for(PhU32 i=0;i<renderState.count;++i){const auto& p=renderState.particles[i];float speed=std::min(1.0f,p.velocity.magnitude()*0.075f);
        float frost=std::clamp(p.frost,0.f,1.f);glColor4f((.12f+speed*.23f)*(1-frost)+.86f*frost,(.49f+speed*.30f)*(1-frost)+.94f*frost,(.85f+speed*.14f)*(1-frost)+frost,1);
        PhVec3 a=p.position-r*p.visualScale-u*p.visualScale,b=p.position+r*p.visualScale-u*p.visualScale,c=p.position+r*p.visualScale+u*p.visualScale,d=p.position-r*p.visualScale+u*p.visualScale;
        glTexCoord2f(0,0);glVertex3fv(&a.x);glTexCoord2f(1,0);glVertex3fv(&b.x);
        glTexCoord2f(1,1);glVertex3fv(&c.x);glTexCoord2f(0,1);glVertex3fv(&d.x);}
    glEnd();glDisable(GL_TEXTURE_2D);glDisable(GL_ALPHA_TEST);glDisable(GL_BLEND);
}
void floorShadows() {
    glDisable(GL_LIGHTING);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);
    const GLdouble clip[4][4]={{1,0,0,6},{-1,0,0,6},{0,0,1,4.8},{0,0,-1,4.8}};
    for(int i=0;i<4;++i){glClipPlane(GL_CLIP_PLANE0+i,clip[i]);glEnable(GL_CLIP_PLANE0+i);}
    for(int sample=0;sample<5;++sample){
        float l[4]={-4.0f+float(sample%3-1)*1.4f,14,6.0f+float(sample/3)*1.8f,1};
        float plane[4]={0,1,0,-0.028f},matrix[16];float dot=l[1]-0.028f;
        for(int col=0;col<4;++col)for(int row=0;row<4;++row)matrix[col*4+row]=(row==col?dot:0)-l[row]*plane[col];
        glPushMatrix();glMultMatrixf(matrix);
        for(size_t i=5;i<renderState.boxes.size();++i){float y=renderState.boxes[i].renderPose.t.y;
            if(y>0 && y<11)cube(renderState.boxes[i],{0.015f,0.03f,0.045f},0.12f);}
        glPopMatrix();
    }
    for(int i=0;i<4;++i)glDisable(GL_CLIP_PLANE0+i);
    glDepthMask(GL_TRUE);glDisable(GL_BLEND);
}
void tankFrame() {
    glDisable(GL_LIGHTING);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);
    color({0.32f,0.73f,0.79f},0.22f);glLineWidth(1);
    for(float y:{0.06f,6.0f}){glBegin(GL_LINE_LOOP);glVertex3f(-6,y,-4.8f);glVertex3f(6,y,-4.8f);glVertex3f(6,y,4.8f);glVertex3f(-6,y,4.8f);glEnd();}
    glBegin(GL_LINES);for(float x:{-6.0f,6.0f})for(float z:{-4.8f,4.8f}){glVertex3f(x,0,z);glVertex3f(x,6,z);}glEnd();
    glDepthMask(GL_TRUE);glDisable(GL_BLEND);
}
struct CameraState{float yaw,pitch,distance,roll;PhVec3 target;bool ortho;};
CameraState dragStart{};
CameraState orbitCamera{};Graphics orbitGraphics{};bool orbitPaused=false;
CameraState cameraState(){return {yaw,pitch,distance,cameraRoll,cameraTarget,orthographic};}
void restoreCamera(const CameraState& c){yaw=c.yaw;pitch=c.pitch;distance=c.distance;cameraRoll=c.roll;cameraTarget=c.target;orthographic=c.ortho;}
PhVec3 cameraDirection(){return PhVec3(cosf(pitch)*sinf(yaw),sinf(pitch),cosf(pitch)*cosf(yaw));}
void cameraAxes(PhVec3& right,PhVec3& up){
    PhVec3 forward=-cameraDirection();right=forward.cross(PhVec3(0,1,0));right.normalize();up=right.cross(forward);
    PhVec3 original=right;right=right*cosf(cameraRoll)+up*sinf(cameraRoll);up=up*cosf(cameraRoll)-original*sinf(cameraRoll);
}
void zoomCamera(float amount){distance=std::clamp(distance*expf(amount),0.25f,120.0f);}
void moveCamera(float dx,float dy,bool shift,bool control){
    if(shift){PhVec3 right,up;cameraAxes(right,up);float scale=2*distance*tanf(43.0f*3.14159265f/360)/float(std::max(1,graphics.hud?height-130:height));
        cameraTarget+=right*(-dx*scale)+up*(dy*scale);}
    else if(control)zoomCamera(dy*0.01f);
    else{yaw-=dx*0.006f;pitch=std::clamp(pitch+dy*0.006f,-1.5698f,1.5698f);}
}
bool overViewport(int x,int y){
    if(x<0 || y<0 || x>=width || y>=height)return false;if(!graphics.hud)return true;
    return x<width-330 && y>=72 && y<height-147 && !(x>=20 && x<700 && y>=84 && y<207);
}
void standardView(int axis,bool opposite){
    cameraRoll=0;orthographic=true;
    if(axis==1){yaw=opposite?3.14159265f:0;pitch=0;}
    if(axis==3){yaw=opposite?-1.5707963f:1.5707963f;pitch=0;}
    if(axis==7){yaw=0;pitch=opposite?-1.5698f:1.5698f;}
}
void frameCamera(bool all){
    PhVec3 lo=physics.activeScene==SceneKind::Rabbit?PhVec3(-2.8f,0,-2.0f):PhVec3(-6,0,-4.8f);
    PhVec3 hi=physics.activeScene==SceneKind::Rabbit?PhVec3(2.8f,5.4f,2.0f):PhVec3(6,6,4.8f);
    renderState.capture();if(all)for(PhU32 i=0;i<renderState.count;++i){PhVec3 p=renderState.particles[i].position;if(!p.isFinite())continue;
        lo.x=std::min(lo.x,p.x);lo.y=std::min(lo.y,p.y);lo.z=std::min(lo.z,p.z);hi.x=std::max(hi.x,p.x);hi.y=std::max(hi.y,p.y);hi.z=std::max(hi.z,p.z);}
    cameraTarget=(lo+hi)*0.5f;distance=std::clamp((hi-lo).magnitude()*0.5f/sinf(43.0f*3.14159265f/360)*1.1f,0.25f,120.0f);
}
void rabbitView(bool transparent=false){
    if(transparent)glColor4f(.48f,.83f,.89f,.25f);else color({0.56f,0.58f,0.61f});const float shine[]={0.10f,0.11f,0.12f,1};glMaterialfv(GL_FRONT_AND_BACK,GL_SPECULAR,shine);glMaterialf(GL_FRONT_AND_BACK,GL_SHININESS,28);
    if(!rabbitDisplayList){rabbitDisplayList=glGenLists(1);if(rabbitDisplayList)glNewList(rabbitDisplayList,GL_COMPILE);
        glBegin(GL_TRIANGLES);for(PhU32 index:physics.rabbit.indices){glNormal3fv(&physics.rabbit.normals[index].x);glVertex3fv(&physics.rabbit.vertices[index].x);}glEnd();
        if(rabbitDisplayList)glEndList();}
    if(rabbitDisplayList)glCallList(rabbitDisplayList);
}
void resetCamera(){yaw=0.65f;pitch=physics.activeScene==SceneKind::Rabbit?0.32f:0.55f;distance=physics.activeScene==SceneKind::Rabbit?16.0f:26.0f;
    cameraTarget=PhVec3(0,2,0);cameraRoll=0;orthographic=false;}
void clipPointer(){
    if(!mouseGrabbed)return;int vw=graphics.hud?width-330:width,vh=graphics.hud?height-130:height,vy=graphics.hud?58:0;
    POINT top{0,height-vy-vh},bottom{vw,height-vy};ClientToScreen(window,&top);ClientToScreen(window,&bottom);
    RECT bounds{top.x,top.y,bottom.x,bottom.y};ClipCursor(&bounds);
}
void releasePointer(){
    grenadePending=false;if(player.altPose && animatedWeapon.available)animatedWeapon.endAlternate(weaponAnimation);player.clear();flyUp=flyDown=flightCancel=false;maxFlightGesture.reset(true);maxFlightGesture.cancelDown=false;if(!mouseGrabbed)return;mouseGrabbed=false;ClipCursor(nullptr);
    if(GetCapture()==window)ReleaseCapture();SetCursor(LoadCursor(nullptr,IDC_ARROW));
}
void grabPointer(){
    // Hidden validation never captures, clips or moves the user's desktop input.
    if(!gunMode || !interactiveSession || !rawMouseReady || GetForegroundWindow()!=GetAncestor(window,GA_ROOT) || !IsWindowVisible(window))return;
    mouseGrabbed=true;SetCapture(window);clipPointer();SetCursor(nullptr);
}
void ensureWeapon(){weaponMesh.build();if(!animatedWeapon.attempted && !animatedWeapon.load("watergun_rig.uxw") && logFile){fprintf(logFile,"Animated weapon asset unavailable; using the original static model.\n");fflush(logFile);}
    if(animatedWeapon.available)weaponMesh.muzzle=animatedWeapon.muzzle(weaponAnimation);}
void setGunMode(bool on,bool capture=true){
    if(on==gunMode)return;
    if(on && ((physics.activeScene!=SceneKind::Rabbit && physics.activeScene!=SceneKind::Legacy) || benchmark.running))return;
    if(on)ensureWeapon();simulationWorker.wait();releasePointer();if(dragging && GetCapture()==window)ReleaseCapture();dragging=false;
    if(on){weaponAnimation.reset();orbitCamera=cameraState();orbitGraphics=graphics;orbitPaused=settings.paused;player.reset(physics.rabbit);
        physics.reset(settings.capacity,shooterApp?SceneKind::Legacy:SceneKind::Rabbit,true,shooterApp);legacyFly=false;maxFlightGesture.reset();gunMode=true;settings.paused=shooterApp && interactiveSession;
        if(shooterApp){player.position=PhVec3(-1.4841f,watergun::eyeHeight,5.5152f);player.yaw=-1.5707963f;player.pitch=-.08f;}
        graphics.surface=true;graphics.reference=false;graphics.foam=false;graphics.hud=false;orthographic=false;
        notice=shooterApp?"[WASD] move  [1-6] ammo  [Wheel] strength or bomb type  [I] inspect  [G] grenade  [Esc] pause":"[WASD] move  [Mouse] aim  hold [LMB] spray  [Esc] release  [Q] orbit";
        if(capture)grabPointer();
    }else{gunMode=false;physics.reset(settings.capacity,SceneKind::Rabbit);restoreCamera(orbitCamera);graphics=orbitGraphics;settings.paused=orbitPaused;
        notice="[MMB] orbit  [Shift]+[MMB] pan  [Ctrl]+[MMB] or [Wheel] zoom";}
    renderState.capture(true);
}
watergun::Shot currentShot(){bool inspecting=weaponAnimation.inspect>=0 || (weaponAnimation.inspectBlend<1 && !weaponAnimation.inspectFrom.empty()) || weaponAnimation.alternate!=WeaponAnimation::AltOff;PhVec3 localDirection(0,0,0);if(animatedWeapon.available){weaponMesh.muzzle=animatedWeapon.muzzle(weaponAnimation);if(inspecting)localDirection=animatedWeapon.muzzleDirection(weaponAnimation);}
    PhVec3 nozzle=weaponMesh.triangles.empty()?PhVec3(.44f,-.29f,-1.35f):weaponMesh.muzzle;if(animatedWeapon.available)nozzle+=PhVec3(.006f*sinf(player.bob*.5f),.008f*sinf(player.bob),0);
    auto shot=watergun::aim(player,physics.rabbit,gunMode && (scriptedGun || (mouseGrabbed && (player.fire || player.blow || player.throwBall || grenadePending))),
    shooterApp?selectedAmmo:watergun::Ammo::Water,nozzle,ammoStrength[size_t(shooterApp?selectedAmmo:watergun::Ammo::Water)],localDirection);shot.bomb=gravityBomb;
    if(shot.firing && !inspecting && renderState.activeScene==SceneKind::Legacy){float nearest=65;
        for(const auto& b:renderState.boxes){float t=nearest;
            if(b.kind==shooter::BodyKind::DemoRabbit){physics.demoRabbitRay(b.renderPose.t,shot.eye,shot.look,nearest);continue;}
            if(shooter::boxRay(shot.eye,shot.look,b.renderPose,b.half,t))nearest=t;}
        PhVec3 delta=shot.eye+shot.look*nearest-shot.origin;delta.normalize();shot.direction=delta;}
    shot.playerPresent=gunMode && shooterApp && !(settings.level==3 && legacyFly);shot.eye=player.position;shot.throwBall=shooterApp && mouseGrabbed && player.throwBall;
    shot.throwGrenade=shooterApp && mouseGrabbed && grenadePending;grenadePending=false;shot.use=shooterApp && mouseGrabbed && usePending;usePending=false;shot.blowing=shooterApp && mouseGrabbed && player.blow && selectedAmmo==watergun::Ammo::Vacuum;shot.firing=gunMode && (scriptedGun || (mouseGrabbed && player.fire));return shot;}
bool vacuumHasAmmo(){return renderState.storedWater>0 || renderState.storedBodies>0;}
void beginLoadedBlow(){if(player.loadedBlow)return;player.loadedBlow=true;
    if(animatedWeapon.available && (weaponAnimation.alternate!=WeaponAnimation::AltOff || weaponAnimation.inspect>=0))animatedWeapon.cancelInspect(weaponAnimation);}
void updateBlowerAnimation(){
    if(renderState.combat.blowBursts>displayedBlowBursts && player.altPose && player.blow){beginLoadedBlow();weaponAnimation.fireVacuum(renderState.combat.blowStrength);}
    displayedBlowBursts=renderState.combat.blowBursts;
    if(player.altPose && player.blow && vacuumHasAmmo())beginLoadedBlow();
    else if(player.altPose && player.blow && player.loadedBlow && weaponAnimation.recoilTime<0){player.loadedBlow=false;if(animatedWeapon.available)animatedWeapon.beginAlternate(weaponAnimation);}
}
void selectAmmo(watergun::Ammo ammo){selectedAmmo=ammo;player.fire=player.throwBall=false;player.blow=player.altPose && ammo==watergun::Ammo::Vacuum;
    if(player.altPose && player.blow && vacuumHasAmmo())beginLoadedBlow();else if(player.loadedBlow && !player.blow){player.loadedBlow=false;if(animatedWeapon.available)animatedWeapon.beginAlternate(weaponAnimation);}weaponKick=0;}
// Slots 1-6: balls, explosive, water, ice, vacuum, grenade (the Implosion ammo, which throws the chosen gravity bomb).
constexpr int ammoSlots=6;
watergun::Ammo ammoSlot(int slot){return slot==3?watergun::Ammo::Ice:slot==4?watergun::Ammo::Vacuum:slot==5?watergun::Ammo::Implosion:watergun::Ammo(slot);}
int slotOf(watergun::Ammo ammo){return ammo==watergun::Ammo::Ice?3:ammo==watergun::Ammo::Vacuum?4:ammo==watergun::Ammo::Implosion?5:int(ammo);}
void cycleAmmo(int direction){selectAmmo(ammoSlot((slotOf(selectedAmmo)+direction+ammoSlots)%ammoSlots));}
// Wheel notches step through the five gravity bombs while the grenade is selected, and wrap round.
void cycleBomb(int direction){gravityBomb=unsigned((int(gravityBomb)+direction+int(shooter::BombCount))%int(shooter::BombCount));}
void pauseShooter(){grenadePending=false;releasePointer();settings.paused=true;}
#include "legacy_player.inl"
void updateMaxFlight(unsigned tick,bool enabled){
    if(settings.level!=3)return;
    bool cancel=maxFlightGesture.observeCancel(flightCancel,tick);
    if(!enabled){maxFlightGesture.reset(true);legacyFly=false;player.vertical=0;return;}
    if(legacyFly){if(!flyUp)maxFlightGesture.reset();if(cancel){legacyFly=false;player.vertical=0;maxFlightGesture.reset(true);}}
    else if(maxFlightGesture.observeHold(true,flyUp,tick)){legacyFly=true;player.vertical=0;maxFlightGesture.mounted(tick,flightCancel);}
}
void advancePlayer(float seconds){
    if(renderState.activeScene==SceneKind::Legacy){advanceLegacyPlayer(seconds);return;}
    if(advanceMaxNoClip(seconds))return;
    player.advance(seconds,physics.rabbit);
    // Player collision reads the same completed poses as rendering. Small
    // debris remains free to pass around the player; cover/targets block walking.
    for(int pass=0;pass<2;++pass)for(const auto& body:renderState.boxes)
        if(body.kind==shooter::BodyKind::Cover || body.kind==shooter::BodyKind::Target){
            PhVec3 center=player.position+PhVec3(0,-1.5f,0),local=body.renderPose%center,half=body.half+PhVec3(.38f,1.12f,.38f);
            if(fabsf(local.x)>=half.x || fabsf(local.y)>=half.y || fabsf(local.z)>=half.z)continue;
            float x=half.x-fabsf(local.x),z=half.z-fabsf(local.z);PhVec3 correction(0,0,0);
            if(x<z)correction.x=local.x<0?-x:x;else correction.z=local.z<0?-z:z;
            PhVec3 world;body.renderPose.M.multiply(correction,world);world.y=0;player.position+=world;
        }
    for(const auto& effect:renderState.effects)if(effect.kind==shooter::EffectKind::Implosion && effect.age>=0){
        PhVec3 delta=shooter::pull(player.position,effect.position,effect.radius,std::min(seconds,.05f)*3*shooter::vacuumStrength(effect));
        delta.y=0;player.position+=delta;
    }
    player.collide(physics.rabbit);
}
bool gunLinear=false;
void gunView(int vw,int vh,int vy){
    if(!gunMode)return;glViewport(0,vy,vw,vh);glDisable(GL_BLEND);glDisable(GL_ALPHA_TEST);glDisable(GL_CULL_FACE);glDisable(GL_FOG);glDisable(GL_SCISSOR_TEST);glDisable(GL_TEXTURE_2D);glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glDepthMask(GL_TRUE);glClearDepth(1);glDepthFunc(GL_LESS);glClear(GL_DEPTH_BUFFER_BIT);glMatrixMode(GL_PROJECTION);glLoadIdentity();gluPerspective(65,double(vw)/vh,.05,10);
    glMatrixMode(GL_MODELVIEW);glLoadIdentity();glEnable(GL_DEPTH_TEST);glEnable(GL_NORMALIZE);glEnable(GL_COLOR_MATERIAL);
    glEnable(GL_LIGHTING);glEnable(GL_LIGHT0);glDisable(GL_LIGHT1);const float light[]={-2,4,2,1},ambient[]={.32f,.32f,.33f,1},diffuse[]={.60f,.59f,.57f,1};
    glLightfv(GL_LIGHT0,GL_POSITION,light);glLightfv(GL_LIGHT0,GL_AMBIENT,ambient);glLightfv(GL_LIGHT0,GL_DIFFUSE,diffuse);
    glTranslatef(.006f*sinf(player.bob*.5f),.008f*sinf(player.bob)-(animatedWeapon.available?0.f:weaponKick*.018f),animatedWeapon.available?0.f:weaponKick*.04f);
    if(!animatedWeapon.available)glRotatef(weaponKick*1.4f,1,0,0);
    const float metal[]={.10f,.10f,.11f,1};glMaterialfv(GL_FRONT_AND_BACK,GL_SPECULAR,metal);glMaterialf(GL_FRONT_AND_BACK,GL_SHININESS,24);
    if(animatedWeapon.available){animatedWeapon.draw(weaponAnimation,gunLinear);if(shooterApp && selectedAmmo==watergun::Ammo::Vacuum && (player.fire || player.blow) && mouseGrabbed && !settings.paused)animatedWeapon.drawVacuum(weaponAnimation,player.blow);}else weaponMesh.draw(gunLinear);
    if(shooterApp && selectedAmmo==watergun::Ammo::Explosive && weaponKick>.3f){
        glDisable(GL_LIGHTING);color({1,.65f,.18f});PhVec3 p=weaponMesh.muzzle+PhVec3(0,0,-.10f);glBegin(GL_TRIANGLES);
        glVertex3f(p.x-.09f,p.y,p.z);glVertex3f(p.x+.09f,p.y,p.z);glVertex3f(p.x,p.y+.14f,p.z-.11f);glEnd();}
    glDisable(GL_LIGHTING);glDisable(GL_DEPTH_TEST);
}
// ---- Pause menu ----
// One scale for the whole menu, so it shrinks to fit a small window (text drops a size below 85%).
// Text is large and high contrast; every control sits in a labelled row or a clearly outlined box.
bool menuControls=false;int menuDropdown=0;float menuScale=1,menuLeft=0,menuForceScale=0;   // menuForceScale: tests only
const Color menuPanel{.094f,.102f,.118f},menuEdge{.235f,.251f,.282f},menuField{.115f,.125f,.145f},menuHot{.18f,.20f,.23f},menuGreen{.24f,.88f,.40f},menuRed{.922f,.353f,.314f},menuKeyEdge{.45f,.47f,.52f};
const char* const shadowLabels[5]={"Off","Very low","Low","Medium","High"};
int menuFont(int f){return menuScale>=.95f?f:std::max(0,f-1);}
float menuPx(int font){return font==2?26.f:font==1?19.f:14.f;}
bool menuHover(float x,float y,float w,float h){return mouseX>=x && mouseX<x+w && mouseY>=y && mouseY<y+h;}
float menuTextWidth(const std::string& t,int f){return integratedOverlay.textWidth(t,menuFont(f));}
// align: 0 = x is the left edge, 1 = x is the centre, 2 = x is the right edge. Centred vertically in a box of height h at y.
// maxW > 0: text wider than that steps down a size, and if the smallest still does not fit it ends in "...".
void menuText(float x,float y,float h,const std::string& t,Color c,int f,int align=0,float maxW=0){int font=menuFont(f);std::string shown=t;
    if(maxW>0){while(font>0 && integratedOverlay.textWidth(shown,font)>maxW)--font;
        if(integratedOverlay.textWidth(shown,font)>maxW){while(shown.size()>1 && integratedOverlay.textWidth(shown+"...",font)>maxW)shown.pop_back();shown+="...";}}
    float w=integratedOverlay.textWidth(shown,font);
    text(align==1?x-w*.5f:align==2?x-w:x,y+h*.5f-menuPx(font)*.64f,shown,c,font);}
void menuBox(float x,float y,float w,float h,Color fill,Color edge,float edgeWidth=1){rect(x,y,w,h,fill);color(edge);glLineWidth(edgeWidth);glBegin(GL_LINE_LOOP);
    glVertex2f(x+.5f,y+.5f);glVertex2f(x+w-.5f,y+.5f);glVertex2f(x+w-.5f,y+h-.5f);glVertex2f(x+.5f,y+h-.5f);glEnd();glLineWidth(1);}
float menuKey(float x,float y,float h,const std::string& label){float w=std::max(h,menuTextWidth(label,1)+h*.55f);menuBox(x,y,w,h,menuField,menuKeyEdge);menuText(x+w*.5f,y,h,label,ink,1,1);return w;}
// HUD text in which [KEY] marks a key: each one is drawn as a small keycap, like the pause
// menu's, and the rest as plain text. Returns the width; draw=false only measures.
float keyText(float x,float y,const std::string& value,Color tint,int font=0,bool draw=true){
    font=std::clamp(font,0,2);const float h=font==2?33.f:font==1?25.f:17.f,top=y+(font==2?2.f:font==1?1.5f:1.f),pad=font==0?5.f:7.f;float pen=x;
    for(size_t at=0;at<value.size();){
        size_t open=value.find('[',at),close=open==std::string::npos?open:value.find(']',open);if(close==std::string::npos)open=std::string::npos;
        std::string plain=value.substr(at,open==std::string::npos?std::string::npos:open-at);
        if(!plain.empty()){if(draw)text(pen,y,plain,tint,font);pen+=integratedOverlay.textWidth(plain,font);}
        if(open==std::string::npos)break;
        std::string key=value.substr(open+1,close-open-1);float tw=integratedOverlay.textWidth(key,font),w=std::max(h,tw+pad*2);
        if(draw){menuBox(pen,top,w,h,menuField,menuKeyEdge);text(pen+(w-tw)*.5f,y,key,ink,font);}
        pen+=w+3;at=close+1;}
    return pen-x;
}
void menuButton(int id,float x,float y,float w,float h,const std::string& label,bool active=false,bool danger=false,int font=1){
    bool hot=menuHover(x,y,w,h);Color accent=danger?menuRed:menuGreen;
    menuBox(x,y,w,h,active?(danger?Color{.30f,.14f,.14f}:Color{.13f,.27f,.18f}):hot?(danger?Color{.26f,.13f,.13f}:menuHot):menuField,active||(hot&&danger)?accent:menuEdge,active?2.f:1.f);
    menuText(x+w*.5f,y,h,label,active?accent:ink,font,1,w-14);buttons.push_back({id,x,y,w,h,true});}
void menuRadio(int id,float x,float y,float w,float h,const std::string& label,bool selected,bool danger){
    bool hot=menuHover(x,y,w,h);Color accent=danger?menuRed:menuGreen;
    menuBox(x,y,w,h,selected?(danger?Color{.30f,.14f,.14f}:Color{.13f,.27f,.18f}):hot?menuHot:menuField,selected?accent:menuEdge,selected?2.f:1.f);
    float cx=x+h*.56f,cy=y+h*.5f,r=h*.22f;color(selected?accent:Color{.62f,.64f,.68f});glLineWidth(2);glBegin(GL_LINE_LOOP);for(int i=0;i<28;++i){float a=i*6.2831853f/28;glVertex2f(cx+cosf(a)*r,cy+sinf(a)*r);}glEnd();glLineWidth(1);
    if(selected){glBegin(GL_TRIANGLE_FAN);glVertex2f(cx,cy);for(int i=0;i<=28;++i){float a=i*6.2831853f/28;glVertex2f(cx+cosf(a)*r*.52f,cy+sinf(a)*r*.52f);}glEnd();}
    menuText(x+h*1.05f,y,h,label,selected?accent:ink,1,0,w-h*1.05f-10);buttons.push_back({id,x,y,w,h,true});}
void menuStepper(int minus,int plus,float x,float y,float w,float h,const std::string& value,bool canMinus,bool canPlus){
    float c=h*1.1f;menuBox(x,y,w,h,menuField,menuEdge);
    for(int side=0;side<2;++side){float bx=side?x+w-c:x;bool on=side?canPlus:canMinus;if(on && menuHover(bx,y,c,h))rect(bx+1,y+1,c-2,h-2,menuHot);
        color(on?ink:Color{.33f,.35f,.38f});glLineWidth(2.5f);float cx=bx+c*.5f,cy=y+h*.5f,a=h*.17f;glBegin(GL_LINES);glVertex2f(cx-a,cy);glVertex2f(cx+a,cy);if(side){glVertex2f(cx,cy-a);glVertex2f(cx,cy+a);}glEnd();glLineWidth(1);
        buttons.push_back({side?plus:minus,bx,y,c,h,on});}
    color(menuEdge);glBegin(GL_LINES);glVertex2f(x+c,y+4);glVertex2f(x+c,y+h-4);glVertex2f(x+w-c,y+4);glVertex2f(x+w-c,y+h-4);glEnd();
    menuText(x+w*.5f,y,h,value,ink,menuTextWidth(value,1)<=w-2*c-8?1:0,1);}
void menuDropHeader(int id,float x,float y,float w,float h,const std::string& value,bool open){
    bool hot=menuHover(x,y,w,h);menuBox(x,y,w,h,open||hot?Color{.14f,.31f,.20f}:Color{.10f,.22f,.15f},menuGreen,open?2.f:1.f);menuText(x+h*.38f,y,h,value,ink,1,0,w-h*1.1f);
    float cx=x+w-h*.5f,cy=y+h*.5f,a=h*.13f;color(ink);glBegin(GL_TRIANGLES);glVertex2f(cx-a*1.4f,cy-a*.7f);glVertex2f(cx+a*1.4f,cy-a*.7f);glVertex2f(cx,cy+a*.9f);glEnd();
    buttons.push_back({id,x,y,w,h,true});}
// Open list under a dropdown. Its buttons go first so they win over whatever the list covers.
void menuDropList(float x,float y,float w,float h,int count,int current,int firstId,const std::function<std::string(int)>& name,const std::function<int(int)>& order=nullptr){
    menuBox(x,y,w,h*count,menuPanel,menuGreen,2);
    // Row r shows choice order(r), so a list can run from best to worst while the ids stay the same.
    for(int r=0;r<count;++r){int i=order?order(r):r;float ry=y+h*r;bool hot=menuHover(x,ry,w,h);if(hot||i==current)rect(x+2,ry+2,w-4,h-4,i==current?Color{.13f,.27f,.18f}:menuHot);
        menuText(x+h*.38f,ry,h,name(i),i==current?menuGreen:ink,1);buttons.insert(buttons.begin(),Button{firstId+i,x,ry,w,h,true});}}
// Note under the "CPU physics" heading: what the mode being hovered (else the selected one) does.
std::string menuModeNote(int level){
    if(level==0)return "Single thread everything";
    if(level==1)return "Multithread everything";
    if(level==2)return "Multithread + optimize more";
    return "Multithread + max effects";}
void drawPauseMenu(){
    // Layout is in design units (760 x 532). The menu has two sizes so the bitmap text stays crisp: full size in a window
    // big enough for it to take about 55% of the width or 68% of the height, else 80% of that with the next smaller text.
    // A window too small even for that shrinks it further, down to 55%.
    const float W=760,H=532;
    const float fit=std::min((float(width)-16)/W,(float(height)-16)/H),want=std::min(float(width)*.55f/W,float(height)*.68f/H);
    menuScale=std::clamp(std::min(fit,want>=.95f?1.f:.8f),.55f,1.f);if(menuForceScale>0)menuScale=menuForceScale;
    const float s=menuScale,pw=W*s,ph=H*s;float ox=(float(width)-pw)*.5f,oy=std::max(8.f,(float(height)-ph)*.5f);
    menuLeft=ox;auto X=[&](float v){return ox+v*s;};auto Y=[&](float v){return oy+v*s;};auto S=[&](float v){return v*s;};
    menuBox(ox,oy,pw,ph,menuPanel,menuEdge);
    glPushMatrix();glTranslatef(X(28),Y(14),0);glScalef(1.25f,1.25f,1);text(0,0,"PHYSIX / REBUILT",ink,menuFont(2));glPopMatrix();
    menuText(X(28),Y(50),S(22),"Demo menu",muted,1);
    // Play / Reset
    {float x=X(28),y=Y(80),w=S(332),h=S(48);bool hot=menuHover(x,y,w,h);rect(x,y,w,h,hot?Color{.36f,.95f,.52f}:menuGreen);
        const Color dark{.04f,.08f,.05f};color(dark);glBegin(GL_TRIANGLES);glVertex2f(x+S(24),y+h*.30f);glVertex2f(x+S(24),y+h*.70f);glVertex2f(x+S(24)+h*.36f,y+h*.5f);glEnd();
        menuText(x+S(24)+h*.36f+S(14),y,h,renderState.combat.shots || renderState.count || renderState.combat.score?"Resume":"Play",dark,2);buttons.push_back({26,x,y,w,h,true});}
    {float x=X(382),y=Y(80),w=S(350),h=S(48);bool hot=menuHover(x,y,w,h);menuBox(x,y,w,h,hot?menuHot:menuField,hot?ink:menuKeyEdge,2);
        menuText(x+S(24),y,h,"Reset demo",ink,2);float kh=S(32),kw=std::max(kh,menuTextWidth("R",1)+kh*.55f);menuKey(x+w-kw-S(16),y+(h-kh)*.5f,kh,"R");buttons.push_back({27,x,y,w,h,true});}
    color(menuEdge);glBegin(GL_LINES);glVertex2f(X(371),Y(140));glVertex2f(X(371),Y(454));glVertex2f(X(28),Y(462));glVertex2f(X(732),Y(462));glEnd();
    std::function<void()> dropList;   // the open dropdown's list: drawn after everything else so no button hides it
    if(menuControls){
        menuText(X(28),Y(140),S(30),"Controls",ink,2);
        struct Row {std::string key,action;};
        const bool maxLevel=settings.level==3;
        std::vector<Row> left{{"WASD","Move"},{"Shift","Run"},{"Space","Jump"},{"Mouse","Aim"},{"LMB","Fire"},{"RMB","Alternate hand pose"},{"1 - 6","Choose ammo"},{"Wheel","Strength / bomb type"},{"F11","Full screen"}};
        std::vector<Row> right{{"G","Throw a gravity bomb"},{"I","Inspect the weapon"},{"E","Use a station"},{"R","Reset demo"},{"Esc","Pause menu"},{maxLevel?playkeys::name(PK_RISE):"F",maxLevel?"Hold 1 s to fly":"Fly"}};
        std::string a=playkeys::name(PK_PREV),b=playkeys::name(PK_NEXT),o=playkeys::name(PK_OVERLAY),d=playkeys::name(PK_DETAILS);
        if(!a.empty() && !b.empty())right.push_back({a+" / "+b,"Cycle modes"});if(!o.empty())right.push_back({o,"Overlay on / off"});if(!d.empty())right.push_back({d,"Overlay details"});
        for(int column=0;column<2;++column){const auto& rows=column?right:left;float x=X(column?382.f:28.f);
            for(size_t i=0;i<rows.size();++i){float y=Y(182.f+float(i)*30.f),h=S(26);menuKey(x,y,h,rows[i].key);menuText(x+S(104),y,h,rows[i].action,ink,1,0,S(column?250.f:230.f));}}
    }else{
        menuText(X(28),Y(140),S(30),"CPU physics",ink,2);
        // What the hovered mode does, else the selected one.
        int shown=settings.level;for(int i=0;i<4;++i)if(menuHover(X(28),Y(200.f+float(i)*42.f),S(316),S(36)))shown=i;
        menuText(X(28),Y(172),S(22),menuModeNote(shown),muted,0,0,S(316));
        const char* const modes[4]={"Crippled - single thread","UnhobbleX","UnhobbleX+","UnhobbleX Max"};const int ids[4]={1,2,34,35};
        for(int i=0;i<4;++i)menuRadio(ids[i],X(28),Y(200.f+float(i)*42.f),S(316),S(36),modes[i],settings.level==i,i==0);
        {std::string a=playkeys::name(PK_PREV),b=playkeys::name(PK_NEXT);float cx=X(28),ky=Y(372),kh=S(28);
            if(!a.empty())cx+=menuKey(cx,ky,kh,a)+S(8);
            if(!a.empty() && !b.empty()){menuText(cx,ky,kh,"/",muted,1);cx+=menuTextWidth("/",1)+S(8);}
            if(!b.empty())cx+=menuKey(cx,ky,kh,b)+S(8);
            if(!a.empty() || !b.empty())menuText(cx+S(4),ky,kh,"Cycle modes",muted,1);}
        {const float tx=X(344)-S(124);menuText(X(28),Y(410),S(38),settings.exact?"Physics threads":"Threads (serial)",ink,1,0,tx-X(28)-S(10));
            menuStepper(3,4,tx,Y(410),S(124),S(38),settings.exact?std::to_string(settings.threads):"1",settings.exact && settings.threads>1,settings.exact && settings.threads<std::min(32,physics.ctl->hw_threads));}
        menuText(X(382),Y(140),S(30),"Graphics",ink,2);
        const float cx=X(732)-S(146),cw=S(146),rh=S(38),lw=cx-X(382)-S(14);
        int match=-1;for(int i=0;i<qualityCount;++i)if(qualityLevel==i && resolutionPercent==qualityPresets[i].resolution && shadowLevel==qualityPresets[i].shadows)match=i;
        menuText(X(382),Y(200),rh,"Quality preset",ink,1,0,lw);menuDropHeader(73,cx,Y(200),cw,rh,match>=0?qualityPresets[match].name:"Custom",menuDropdown==1);
        menuText(X(382),Y(250),rh,"Resolution scale",ink,1,0,lw);char value[32];sprintf(value,"%d%%",resolutionPercent);
        menuStepper(64,65,cx,Y(250),cw,rh,value,resolutionPercent>10,resolutionPercent<100);
        menuText(X(382),Y(300),rh,"Shadow quality",ink,1,0,lw);menuDropHeader(74,cx,Y(300),cw,rh,shadowLabels[std::clamp(shadowLevel,0,4)],menuDropdown==2);
        menuText(X(382),Y(350),rh,"FPS limit",ink,1,0,lw);menuStepper(71,72,cx,Y(350),cw,rh,renderCap?std::to_string(renderCap):"Off",renderCapIndex()>0,renderCapIndex()<int(sizeof(renderCaps)/sizeof(renderCaps[0]))-1);
        if(menuDropdown==1)dropList=[&,cx,cw,rh,match](){menuDropList(cx,Y(200)+rh,cw,S(34),qualityCount,match,80,[&](int i){return std::string(qualityPresets[i].name);},[](int r){return r<4?3-r:r;});};
        if(menuDropdown==2)dropList=[&,cx,cw,rh](){menuDropList(cx,Y(300)+rh,cw,S(34),5,std::clamp(shadowLevel,0,4),66,[&](int i){return std::string(shadowLabels[i]);},[](int r){return 4-r;});};
    }
    // Bottom row
    {float y=Y(474),h=S(40);
        {float w=S(200),x=X(732)-w;menuButton(29,x,y,w,h,menuControls?"Back":"Controls",menuControls);
            if(!menuControls){float ix=x+S(20),iy=y+h*.5f-S(9),iw=S(30),ih=S(18);color(ink);glLineWidth(2);glBegin(GL_LINE_LOOP);glVertex2f(ix,iy);glVertex2f(ix+iw,iy);glVertex2f(ix+iw,iy+ih);glVertex2f(ix,iy+ih);glEnd();glLineWidth(1);
                glBegin(GL_QUADS);for(int r=0;r<2;++r)for(int c=0;c<5;++c){float qx=ix+S(4)+c*S(5.2f),qy=iy+S(4)+r*S(5.5f);glVertex2f(qx,qy);glVertex2f(qx+S(3),qy);glVertex2f(qx+S(3),qy+S(3));glVertex2f(qx,qy+S(3));}glEnd();
                glBegin(GL_QUADS);glVertex2f(ix+S(8),iy+S(12));glVertex2f(ix+iw-S(8),iy+S(12));glVertex2f(ix+iw-S(8),iy+S(14.5f));glVertex2f(ix+S(8),iy+S(14.5f));glEnd();}}
        {float w=S(170);menuButton(28,X(28),y,w,h,"Exit game",false,true);}}
    {float b=S(34);menuButton(26,X(732)-b,Y(14),b,b,"X");}   // closes only the menu and resumes
    if(dropList)dropList();
}
// The screen dims before the overlay is drawn, so the overlay stays readable; the menu panel is
// drawn after it (finishPauseMenu), so the panel is always on top of the overlay.
void drawPauseDim(){glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);rect(0,0,float(width),float(height),{0,0,0},.55f);glDisable(GL_BLEND);}
bool pauseMenuQueued=false;
void finishPauseMenu(){if(!pauseMenuQueued)return;pauseMenuQueued=false;drawPauseMenu();}
void shooterHUD(float centerX,float centerY){
    char label[160];
    bool menuVisible=(settings.paused || !mouseGrabbed) && (interactiveSession || menuPreview);
    if(!menuVisible){float x=std::max(0.f,float(width)-190),y=12;bool vacuum=selectedAmmo==watergun::Ammo::Vacuum,grenade=selectedAmmo==watergun::Ammo::Implosion;
        std::vector<std::pair<std::string,Color>> lines;
        if(grenade){sprintf(label,"BOMB %u/%u  %s",gravityBomb+1,unsigned(shooter::BombCount),shooter::bombName(gravityBomb));lines.push_back({label,cyan});lines.push_back({shooter::bombInfo(gravityBomb),muted});lines.push_back({"[WHEEL] SWITCHES TYPE",muted});}
        else{sprintf(label,"STRENGTH %d%%",int(ammoStrength[size_t(selectedAmmo)]*100+.5f));lines.push_back({label,muted});
            if(vacuum){lines.push_back({"[LMB] SUCK  [RMB] BLOW",muted});sprintf(label,"HELD %u WATER / %u OBJ",renderState.storedWater,renderState.storedBodies);lines.push_back({label,muted});}
            lines.push_back({std::string("[G] BOMB: ")+shooter::bombName(gravityBomb),muted});}
        rect(x,y,178,5+ammoSlots*22.f+6+float(lines.size())*20.f+4,{.094f,.102f,.118f});
        for(int i=0;i<ammoSlots;++i){watergun::Ammo ammo=ammoSlot(i);bool active=selectedAmmo==ammo;float row=y+5+i*22.f;
            if(active){rect(x+4,row,170,21,{.13f,.27f,.19f});rect(x+4,row,3,21,cyan);}
            keyText(x+12,row+2,"["+std::to_string(i+1)+"] "+watergun::ammoName(ammo),active?cyan:muted);
            buttons.push_back({40+i,x+4,row,170,21,true});}
        for(size_t i=0;i<lines.size();++i)keyText(x+12,y+5+ammoSlots*22.f+7+float(i)*20.f,lines[i].first,lines[i].second);}
    if(hitMarker>0){color(ink);glLineWidth(2);glBegin(GL_LINES);for(float sign:{-1.f,1.f}){
        glVertex2f(centerX+sign*9,centerY+9);glVertex2f(centerX+sign*15,centerY+15);
        glVertex2f(centerX+sign*9,centerY-9);glVertex2f(centerX+sign*15,centerY-15);}glEnd();}
    if(int station=demos::nearest(player.position);station>=0 && !settings.paused && mouseGrabbed){
        sprintf(label,"[E]  %s   %s",renderState.stations[size_t(station)].running?"STOP":"START",demos::name(unsigned(station)));
        rect(centerX-170,centerY+70,340,34,{.094f,.102f,.118f});keyText(centerX-156,centerY+77,label,ink);}
    if(!settings.paused && mouseGrabbed)return;
    if(!interactiveSession && !menuPreview)return;
    drawPauseDim();pauseMenuQueued=true;
}
void gunHUD(){
    if(!gunMode)return;glViewport(0,0,width,height);glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,width,height,0,-1,1);
    glMatrixMode(GL_MODELVIEW);glLoadIdentity();glDisable(GL_DEPTH_TEST);glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);
    float vw=float(graphics.hud?width-330:width),vh=float(graphics.hud?height-130:height),vy=graphics.hud?58.f:0.f;
    float x=vw*.5f,y=float(height)-vy-vh*.5f;bool firing=scriptedGun || (mouseGrabbed && player.fire);
    glLineWidth(2);color(firing?cyan:ink);glBegin(GL_LINES);
    glVertex2f(x-12,y);glVertex2f(x-5,y);glVertex2f(x+5,y);glVertex2f(x+12,y);
    glVertex2f(x,y-12);glVertex2f(x,y-5);glVertex2f(x,y+5);glVertex2f(x,y+12);glEnd();
    rect(x-1,y-1,2,2,cyan);
    if(shooterApp){shooterHUD(x,y);return;}
    if(!graphics.hud){rect(20,18,565,75,{.094f,.102f,.118f});text(34,27,"WATER GUN / CPU JOLT",cyan,1);
        keyText(34,59,"[WASD] move   [Shift] run   [Space] jump   [LMB] spray",ink);
        rect(20,float(height-60),650,40,{.094f,.102f,.118f});
        keyText(34,float(height-50),mouseGrabbed?"[Esc] / [Tab] release mouse   [Q] orbit view   [H] controls":scriptedGun?"Background preview / simulated water stream":"Click the scene to aim   [Q] orbit view   [H] controls",muted);}
    char status[100];sprintf(status,"%s   %u / %d particles",settings.paused?"Paused":firing?"Spraying":"Ready",renderState.count,settings.capacity);
    text(vw-300,float(height)-vy-30,status,cyan);
}
void navigationTest(){
    CameraState saved=cameraState();bool savedHUD=graphics.hud;resetCamera();CameraState initial=cameraState();
    moveCamera(40,20,false,false);
    require(yaw!=initial.yaw && pitch!=initial.pitch && distance==initial.distance && cameraTarget==initial.target,"MMB orbit changed the wrong camera properties.");
    CameraState orbit=cameraState();moveCamera(20,10,true,false);
    require(cameraTarget!=orbit.target && yaw==orbit.yaw && pitch==orbit.pitch && distance==orbit.distance,"Shift+MMB pan failed.");
    CameraState pan=cameraState();moveCamera(0,20,false,true);
    require(distance>pan.distance && cameraTarget==pan.target && yaw==pan.yaw && pitch==pan.pitch,"Ctrl+MMB zoom failed.");
    zoomCamera(-100);require(distance==0.25f,"Near zoom limit failed.");zoomCamera(100);require(distance==120.0f,"Far zoom limit failed.");
    for(int axis:{1,3,7})for(bool opposite:{false,true}){standardView(axis,opposite);PhVec3 direction=cameraDirection();
        float component=axis==1?direction.z:axis==3?direction.x:direction.y;
        require(orthographic && (opposite?-component:component)>0.999f,"Numpad axis view failed.");
        PhVec3 right,up;cameraAxes(right,up);require(right.isFinite() && up.isFinite() && fabsf(right.dot(up))<0.0001f,"Axis view camera basis failed.");}
    frameCamera(false);require(cameraTarget.isFinite() && distance>1 && distance<120,"Frame subject failed.");
    graphics.hud=true;require(overViewport(100,300) && !overViewport(width-100,300) && !overViewport(100,100),"Viewport hit testing failed.");
    graphics.hud=false;require(overViewport(100,100),"Maximized viewport hit testing failed.");
    restoreCamera(saved);graphics.hud=savedHUD;
}
#include "combat_render.inl"
#include "legacy_render.inl"
// Very low / Low: no shadow map; soft dark discs under moving objects stand in for shadows.
void blobShadows(){
    glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);
    glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(-2,-2);
    PhVec3 eye=gunMode?player.position:cameraTarget+cameraDirection()*distance;unsigned drawn=0;
    std::vector<const Box*> floors;for(const auto& s:renderState.boxes)if(!s.dynamic && !s.paddle && s.kind!=shooter::BodyKind::DemoRabbit && s.kind!=shooter::BodyKind::DemoGlass && s.kind!=shooter::BodyKind::ZeroCeiling)floors.push_back(&s);
    for(const auto& b:renderState.boxes){
        if(!b.dynamic || b.kind==shooter::BodyKind::GlassShard || b.kind==shooter::BodyKind::Debris)continue;
        const PhMat34& m=b.renderPose;PhVec3 p=m.t;if((p-eye).magnitudeSquared()>70*70)continue;
        float ex=fabsf(m.M(0,0))*b.half.x+fabsf(m.M(0,1))*b.half.y+fabsf(m.M(0,2))*b.half.z,ez=fabsf(m.M(2,0))*b.half.x+fabsf(m.M(2,1))*b.half.y+fabsf(m.M(2,2))*b.half.z;
        float ey=fabsf(m.M(1,0))*b.half.x+fabsf(m.M(1,1))*b.half.y+fabsf(m.M(1,2))*b.half.z;
        // Land on the highest surface under the object: a straight ray down through the static boxes.
        float below=20;bool found=false;for(const Box* s:floors){float t=below;if(shooter::boxRay(p,PhVec3(0,-1,0),s->renderPose,s->half,t)){below=t;found=true;}}
        if(!found)continue;float ground=p.y-below,height=std::max(p.y-ey-ground,0.f);if(height>14)continue;
        float radius=std::max(ex,ez)*.95f+.05f+height*.04f,alpha=.42f/(1+height*.30f);if(radius<.12f)continue;
        glBegin(GL_TRIANGLE_FAN);glColor4f(0,0,0,alpha);glVertex3f(p.x,ground+.035f,p.z);glColor4f(0,0,0,0);
        for(int i=0;i<=14;++i){float a=float(i)*6.2831853f/14;glVertex3f(p.x+cosf(a)*radius,ground+.035f,p.z+sinf(a)*radius);}glEnd();
        if(++drawn>=300)break;}
    glDisable(GL_POLYGON_OFFSET_FILL);glDepthMask(GL_TRUE);glDisable(GL_BLEND);glEnable(GL_LIGHTING);
}
float testFlowSeconds=-1;
void sceneView() {
    bool classic=renderState.activeScene==SceneKind::Legacy,open=renderState.activeScene!=SceneKind::Tank;
    int viewWidth=graphics.hud?width-330:width,viewHeight=graphics.hud?height-130:height,viewY=graphics.hud?58:0;
    bool advanced=waterRenderer.beginScene(viewWidth,viewHeight,graphics.reference && graphics.surface,classic && waterRenderer.quality.shadows);
    if(advanced && graphics.surface)waterRenderer.prepare(renderState.particles.data(),renderState.count,renderState.renderRevision());
    uint64_t shadowKey=renderState.renderRevision()*1099511628211ull ^ (uint64_t(renderState.count)<<8) ^ renderState.boxes.size();
    if(classic && waterRenderer.quality.shadowInterval>1){uint64_t revision=renderState.renderRevision();
        shadowKey=(((revision>>32)<<32)|((revision&0xffffffffull)/uint64_t(waterRenderer.quality.shadowInterval)))*1099511628211ull;}
    refreshRocks();
    // Between physics steps fast water keeps moving and young gun water stays on the muzzle.
    waterRenderer.flowSeconds=testFlowSeconds>=0?testFlowSeconds:interactiveSession && !settings.paused?float(std::clamp((now()-renderState.captureTime)/1000.,0.,double(renderState.stepSeconds))):0.f;
    carryBodies(waterRenderer.flowSeconds);
    {PhVec3 shift(0,0,0);if(gunMode){PhVec3 n=weaponMesh.triangles.empty()?PhVec3(.44f,-.29f,-1.35f):weaponMesh.muzzle;shift=player.position-player.direction()*n.z+player.side()*n.x+player.up()*n.y-renderState.muzzleOrigin;}
        waterRenderer.barrelShift[0]=shift.x;waterRenderer.barrelShift[1]=shift.y;waterRenderer.barrelShift[2]=shift.z;}
    PhVec3 shadowAnchor(0,0,0);if(classic){PhVec3 center=gunMode?player.position:cameraTarget;
        int cellX=int(floorf(center.x/2.f)),cellZ=int(floorf(center.z/2.f));shadowAnchor=PhVec3(float(cellX)*2,0,float(cellZ)*2);
        shadowKey=(shadowKey^uint64_t(uint32_t(cellX)))*1099511628211ull;shadowKey=(shadowKey^uint64_t(uint32_t(cellZ)))*1099511628211ull;}
    if(advanced && (classic || graphics.reference) && waterRenderer.beginShadow(shadowKey,classic,shadowAnchor.x,shadowAnchor.z)){
        if(classic)legacyGeometry(true);else{
        for(size_t i=0;i<renderState.boxes.size();++i)if(open || i<1 || i>4)cube(renderState.boxes[i],{1,1,1});
        if(open)rabbitView();drawRocks();
        }
        waterRenderer.endShadow(renderState.particles.data(),renderState.count,classic?glassShadowCasters:nullptr);
    }
    if(!advanced)glViewport(0,viewY,viewWidth,viewHeight);
    glDisable(GL_DEPTH_TEST);glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);
    if(advanced)waterRenderer.background(graphics.warm,graphics.reference);
    glMatrixMode(GL_PROJECTION);glLoadIdentity();double aspect=double(viewWidth)/viewHeight;
    if(orthographic && !gunMode){double half=distance*tan(43.0*3.141592653589793/360);glOrtho(-half*aspect,half*aspect,-half,half,0.1,180);}
    else gluPerspective(gunMode?65:43,aspect,0.1,180);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    PhVec3 eye=cameraTarget+cameraDirection()*distance,right,up;cameraAxes(right,up);
    PhVec3 target=cameraTarget;if(gunMode){eye=player.position;target=eye+player.direction();right=player.side();up=player.up();}
    gluLookAt(eye.x,eye.y,eye.z,target.x,target.y,target.z,up.x,up.y,up.z);
    glEnable(GL_DEPTH_TEST); glEnable(GL_NORMALIZE); glEnable(GL_COLOR_MATERIAL);
    glEnable(GL_LIGHTING); glEnable(GL_LIGHT0);glEnable(GL_LIGHT1);
    const float light[] = {-4,14,9,1},referenceLight[]={-8,18,11,1},ambient[] = {0.24f,0.30f,0.37f,1}, diffuse[] = {0.8f,0.88f,1,1};
    glLightfv(GL_LIGHT0,GL_POSITION,graphics.reference?referenceLight:light); glLightfv(GL_LIGHT0,GL_AMBIENT,ambient); glLightfv(GL_LIGHT0,GL_DIFFUSE,diffuse);
    const float rimPosition[]={8,6,-7,1},rimCool[]={0.12f,0.50f,0.70f,1},rimWarm[]={0.95f,0.38f,0.10f,1};
    glLightfv(GL_LIGHT1,GL_POSITION,rimPosition);glLightfv(GL_LIGHT1,GL_DIFFUSE,graphics.warm?rimWarm:rimCool);
    if(open && graphics.reference){const float key[]={0.95f,0.94f,0.92f,1},fill[]={0.30f,0.30f,0.32f,1},rim[]={0.12f,0.13f,0.15f,1};
        glLightfv(GL_LIGHT0,GL_DIFFUSE,key);glLightfv(GL_LIGHT0,GL_AMBIENT,fill);glLightfv(GL_LIGHT1,GL_DIFFUSE,rim);}
    const float specular[]={0.40f,0.45f,0.50f,1};glMaterialfv(GL_FRONT_AND_BACK,GL_SPECULAR,specular);
    glMaterialf(GL_FRONT_AND_BACK,GL_SHININESS,72);glLightfv(GL_LIGHT0,GL_SPECULAR,diffuse);
    const float fogColor[]={0.06f,0.10f,0.16f,1};
    glFogi(GL_FOG_MODE,GL_LINEAR);glFogfv(GL_FOG_COLOR,fogColor);glFogf(GL_FOG_START,28);glFogf(GL_FOG_END,70);glEnable(GL_FOG);
    if(classic)legacyWorld(eye);else{
    if(advanced && (graphics.reference || open)){glDisable(GL_LIGHTING);waterRenderer.floorMaterial(float(renderState.simulatedSeconds),graphics.warm,graphics.reference,open);
        float groundY=open?0.018f:-0.95f;
        glBegin(GL_QUADS);glVertex3f(-70,groundY,-70);glVertex3f(-70,groundY,70);glVertex3f(70,groundY,70);glVertex3f(70,groundY,-70);glEnd();
        waterRenderer.fixed();glEnable(GL_LIGHTING);
    }else decoration({0,open?-0.08f:-1.03f,0},{70,0.08f,70},{0.075f,0.105f,0.135f});glDisable(GL_FOG);
    if(!open){
    decoration({0,-0.72f,0},{7.2f,0.22f,5.9f},{0.07f,0.09f,0.12f});
    decoration({0,-0.45f,0},{6.5f,0.08f,5.3f},{0.09f,0.12f,0.15f});
    }else rabbitView();
    for (size_t i = 0; i < renderState.boxes.size(); ++i) {
        if (!open && i >= 1 && i <= 4) continue;
        const auto& b = renderState.boxes[i];
        bool scaled=beginVacuumScale(b);
        if(shooterApp)combatBody(b);else cube(b,graphics.reference?Color{0.52f,0.57f,0.64f}:b.paddle ? amber : b.dynamic ? Color{0.95f,0.48f,0.18f} : i == 0 ? Color{0.20f,0.30f,0.35f} : Color{0.37f,0.47f,0.54f});
        endVacuumScale(scaled);
    }
    drawRocks();
    if(!open){
    // A metal outlet around the existing emitter; decorative geometry only.
    decoration({-5.65f,4.28f,0},{0.45f,0.67f,0.88f},{0.26f,0.34f,0.40f});
    decoration({-5.18f,4.28f,0},{0.025f,0.49f,0.71f},{0.025f,0.045f,0.065f});
    glDisable(GL_LIGHTING);
    color({0.24f,0.36f,0.40f});if(advanced)waterRenderer.floorMaterial(float(renderState.simulatedSeconds),graphics.warm,graphics.reference);
    glBegin(GL_QUADS);glVertex3f(-6,0.018f,-4.8f);glVertex3f(-6,0.018f,4.8f);glVertex3f(6,0.018f,4.8f);glVertex3f(6,0.018f,-4.8f);glEnd();
    if(advanced)waterRenderer.fixed();if(!graphics.reference || !waterRenderer.shadowReady)floorShadows();
    glLineWidth(1);color({0.14f,0.20f,0.25f});
    if(!graphics.reference){
    glBegin(GL_LINES);
    for(int i=-16;i<=16;i+=2){glVertex3f(float(i),-0.94f,-18);glVertex3f(float(i),-0.94f,18);glVertex3f(-18,-0.94f,float(i));glVertex3f(18,-0.94f,float(i));}
    glEnd();
    }
    Color accent=graphics.warm?Color{1.0f,0.51f,0.16f}:Color{0.18f,0.86f,0.98f};
    if(!graphics.reference){for(float z:{-5.32f,5.32f})decoration({0,-0.42f,z},{6.45f,0.018f,0.025f},accent);
        for(float x:{-6.52f,6.52f})decoration({x,-0.42f,0},{0.025f,0.018f,5.35f},accent);}
    }
    }
    if(classic && waterRenderer.quality.blobs)blobShadows();
    combatEffects();if(classic)workshopEffects(right,up);
    if(!graphics.surface || !advanced)particlesView(right,up);
    else if(!graphics.reference && !gunMode && !classic)waterRenderer.spray(renderState.particles.data(),renderState.count);
    // With no water in view the surface targets stay empty; compositing still runs.
    {ViewVolume view;view.capture();waterRenderer.skipWater=viewCulling && !view.anyWater(renderState.particles.data(),renderState.count);}
    gunLinear=advanced && graphics.surface && renderState.count>0;
    if(advanced)waterRenderer.finish(renderState.particles.data(),renderState.count,graphics.surface && renderState.count>0,graphics.foam && waterRenderer.quality.foam,graphics.warm,graphics.bloom && !graphics.reference && waterRenderer.quality.bloom,graphics.reference,0,viewY,gunMode || classic,gunMode?gunView:nullptr);
    else if(gunMode)gunView(viewWidth,viewHeight,viewY);
    if(!open)tankFrame();glDisable(GL_DEPTH_TEST);glDisable(GL_BLEND);
}
// Bodies carry on along their last velocity between steps, as the water does,
// so the two stay together at the slower physics rates.
void carryBodies(float seconds){
    for(auto& b:renderState.boxes){if(!b.moving)continue;b.renderPose=b.stepPose;if(seconds<=0)continue;b.renderPose.t+=b.drift*seconds;
        const float speed=b.turn.magnitude(),angle=speed*seconds;if(angle<1e-4f)continue;const PhVec3 axis=b.turn*(1/speed);const float c=cosf(angle),s=sinf(angle);
        for(auto& column:b.renderPose.M.c){const PhVec3 v=column;column=v*c+axis.cross(v)*s+axis*(axis.dot(v)*(1-c));}}
}
void render() {
    renderState.capture();
    glClearColor(0.035f,0.058f,0.09f,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    sceneView();buttons.clear();
    if(!graphics.hud){gunHUD();if(shooterApp || gunMode){integratedOverlay.draw();finishPauseMenu();}if(hostCaptureRequested){captureName="embedded-tab.bmp";captureFrame();hostCaptureRequested=false;}else if(preview)captureFrame();SwapBuffers(dc);return;}
    glViewport(0,0,width,height); glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0,width,height,0,-1,1);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity(); buttons.clear();
    float panel = float(width-330), x = panel+24, w = 282;
    rect(0,0,float(width),72,{0.045f,0.073f,0.11f});
    rect(24,23,4,27,cyan); text(42,17,"UNHOBBLEX",ink,1); text(194,22,"/  PHYSICS PLAYGROUND",muted);
    text(float(width-285),24,"CPU JOLT",cyan);
    rect(20,84,680,123,{0.042f,0.071f,0.105f});
    text(28,94,physics.activeScene==SceneKind::Rabbit?"02 / RABBIT":"01 / FLUID LAB",ink,1);
    button(23,235,90,95,"T  Tank",physics.activeScene==SceneKind::Tank,!benchmark.running);
    button(24,342,90,110,"J  Rabbit",physics.activeScene==SceneKind::Rabbit,!benchmark.running && physics.rabbitAvailable);
    button(25,464,90,154,"Q  Water gun",gunMode,physics.activeScene==SceneKind::Rabbit && !benchmark.running);
    if(!preview){char fps[32];sprintf(fps,"%.0f fps",1000.0/std::max(0.1,frameMS));text(632,99,fps,muted);}
    text(28,130,gunMode?"Water gun / click scene to aim / Q returns to orbit":physics.activeScene==SceneKind::Rabbit?"Open floor / viscous fluid / CPU Jolt":graphics.surface && waterRenderer.available?(graphics.reference?"Opaque white fluid / CPU SPH simulation":"Refractive water / CPU SPH simulation"):"Particle view / CPU SPH simulation",muted);
    button(21,28,164,106,"M  FleX",graphics.reference && graphics.surface && waterRenderer.available,waterRenderer.available);
    button(16,146,164,92,"Water",graphics.surface && !graphics.reference && waterRenderer.available,waterRenderer.available);
    button(17,250,164,100,"Particles",!graphics.surface || !waterRenderer.available);
    button(18,362,164,93,"F  Foam",graphics.foam && !graphics.reference,waterRenderer.available && !graphics.reference);
    button(19,467,164,108,graphics.warm?"L  Sunset":"L  Studio",graphics.warm,waterRenderer.available);
    button(20,587,164,100,"G  Glow",graphics.bloom && !graphics.reference,waterRenderer.available && !graphics.reference);
    rect(panel,72,330,float(height-72),{0.052f,0.082f,0.12f});
    bool available = !benchmark.running;
    text(x,94,"EXECUTION",muted);
    bool exact = benchmark.running ? benchmark.exactPass() : settings.exact;
    button(1,x,122,134,"1  Off",!exact,available); button(2,x+146,122,136,"2  Exact",exact,available);
    text(x,169, exact ? "UnhobbleX threading enabled" : "Crippled - single thread / serial frame",exact ? cyan : muted);
    text(x,205,"PHYSICS THREADS",muted);
    button(3,x,231,42,"-",false,available && exact && settings.threads>1);
    char label[160]; sprintf(label,"%d / %d",exact?settings.threads:1,std::min(32,physics.ctl->hw_threads)); text(x+64,233,label,ink,1);
    button(4,x+w-42,231,42,"+",false,available && exact && settings.threads<std::min(32,physics.ctl->hw_threads));
    text(x,278,exact?"Includes the calling thread.":"Physics, then render; no helpers.",muted);
    text(x,315,"PARTICLE CAPACITY",muted);
    button(5,x,341,86,"6,000",settings.capacity==6000,available);
    button(6,x+98,341,86,"12,000",settings.capacity==12000,available);
    button(7,x+196,341,86,"24,000",settings.capacity==24000,available);
    text(x,389,"SCENE",muted);
    button(8,x,415,134,settings.paused?"P  Resume":"P  Pause",settings.paused,available);
    button(9,x+146,415,136,"R  Reset",false,available);
    button(10,x,461,134,"E  Emitter",settings.emitter && !gunMode,available && !gunMode);
    button(11,x+146,461,136,"B  Drop cube",false,available);
    button(12,x,507,282,benchmark.running ? "Esc  Cancel benchmark" : "A  Run A/B benchmark",benchmark.running,true);
    button(13,x,553,282,"O  Open results folder",false,true);
    button(14,x,599,134,"N  Single step",false,available && settings.paused);
    button(15,x+146,599,136,"C  Camera",false,true);
    sprintf(label,settings.level>=2?"Physics rate: %.0f Hz":"Fixed timestep: 1/%.0f second",physicsHertz());text(x,651,label,muted);
    text(x,675,waterRenderer.available?"GPU visuals / CPU physics":"Particle fallback / CPU physics",muted);
    if (benchmark.running) {
        rect(24,float(height-192),panel-48,100,{0.065f,0.11f,0.16f});
        sprintf(label,"A/B benchmark  /  pass %d of 4  /  %s",benchmark.pass+1,benchmark.exactPass()?"Exact":"Off");
        text(42,float(height-178),label,cyan,1);
        sprintf(label,"%s  %d / %d steps",benchmark.step<settings.warmup?"Warmup":"Measuring",
            benchmark.step<settings.warmup?benchmark.step:benchmark.step-settings.warmup,
            benchmark.step<settings.warmup?settings.warmup:settings.steps);
        text(42,float(height-146),label,muted);
        rect(42,float(height-115),panel-84,3,{0.13f,0.22f,0.30f});
        rect(42,float(height-115),(panel-84)*(benchmark.pass+float(benchmark.step)/(settings.steps+settings.warmup))/4,3,cyan);
    }
    float y = float(height-82);
    rect(24,y-65,panel-48,58,{0.055f,0.09f,0.135f});
    float graphW = panel-76, graphX = 38;
    float maximum = 16.667f;
    for (float v : renderState.history) maximum = std::max(maximum,v*1.1f);
    color({0.18f,0.30f,0.38f}); glBegin(GL_LINES); float budgetY = y-15-16.667f/maximum*36;
    glVertex2f(graphX,budgetY); glVertex2f(graphX+graphW,budgetY); glEnd();
    color(cyan); glBegin(GL_LINE_STRIP);
    unsigned n = std::min<unsigned>(renderState.historyCount,(unsigned)renderState.history.size());
    for (unsigned i=0;i<n;++i) { float v=renderState.history[(renderState.historyCount-n+i)%renderState.history.size()];
        glVertex2f(graphX+graphW*i/239,y-15-v/maximum*36); }
    glEnd(); text(graphX,y-63,"PHYSICS STEP HISTORY",muted);
    rect(0,float(height-82),panel,82,{0.045f,0.073f,0.11f});
    sprintf(label,"%.2f ms",renderState.smoothedMS); text(26,float(height-73),label,ink,2); text(26,float(height-38),"CPU physics",muted);
    sprintf(label,"%u / %u",renderState.simulatedCount,renderState.count); text(210,float(height-73),label,ink,2); text(210,float(height-38),"simulated / visible",muted);
    sprintf(label,"%u",renderState.helpersThisStep); text(395,float(height-73),label,cyan,2); text(395,float(height-38),"helpers / last collision",muted);
    if(waterRenderer.available && waterRenderer.gpuMS>=0)sprintf(label,"%.2f ms",waterRenderer.gpuMS);
    else if(preview)strcpy(label,"Preview");else sprintf(label,"%.0f fps",1000.0/std::max(0.1,frameMS));
    text(640,float(height-73),label,ink,2);
    text(640,float(height-38),waterRenderer.available && waterRenderer.gpuMS>=0?"GPU graphics":"frame rate",muted);
    if (!benchmark.running) {
        rect(20,float(height-194),float(width-370),49,{0.042f,0.071f,0.105f});
        std::string status = settings.paused ? "Paused / N steps once" : !settings.exact ? "Crippled - single thread / serial physics and rendering" : renderState.parallelThisStep ? "Working / parallel collision" : "Exact / waiting for enough collision work";
        text(28,float(height-187),status,renderState.parallelThisStep?cyan:muted);
        keyText(28,float(height-164),notice,muted);
    }
    gunHUD();if(shooterApp || gunMode){integratedOverlay.draw();finishPauseMenu();}if(preview)captureFrame();
    SwapBuffers(dc);
}

void selectExecutionLevel(int level){
    simulationWorker.wait();int previous=settings.level;settings.level=std::clamp(level,0,3);settings.exact=settings.level>0;
    if(double recent=recentStepMS(physics);recent>0)pg_overlay_step_ms=recent;
    physics.mode(settings.exact,settings.threads);physics.executionLevel=settings.level;
    if(previous!=settings.level && (previous==3 || settings.level==3)){legacyFly=flyUp=flyDown=flightCancel=false;player.vertical=0;maxFlightGesture.reset();maxFlightGesture.cancelDown=false;}
    integratedOverlay.refresh=0;renderState.capture(true);
}
void act(int id) {
    if (benchmark.running && id!=12 && id!=13 && id!=15 && !(id>=16 && id<=22)) return;
    if(id<=14 || id==23 || id==24 || id==25 || id==27)simulationWorker.wait();
    if(id==26 || id==27 || id==28)menuControls=false;
    if(id==29){menuControls=!menuControls;menuDropdown=0;return;}
    if(id==73 || id==74){int which=id-72;menuDropdown=menuDropdown==which?0:which;return;}
    menuDropdown=0;
    switch (id) {
    case 1: case 2:case 34:case 35:selectExecutionLevel(id==1?0:id==2?1:id==34?2:3);break;
    case 3: case 4:
        if(!settings.exact)break;
        settings.threads = std::clamp(settings.threads+(id==3?-1:1),1,std::min(32,physics.ctl->hw_threads));
        physics.mode(settings.exact,settings.threads);physics.executionLevel=settings.level; break;
    case 5: case 6: case 7: settings.capacity = id==5?6000:id==6?12000:24000; physics.reset(settings.capacity); break;
    case 8: if(shooterApp){if(settings.paused){settings.paused=false;grabPointer();}else pauseShooter();}else settings.paused = !settings.paused; break;
    case 9: physics.reset(settings.capacity); notice = "Scene reset. Same seed and timestep."; break;
    case 10: if(!gunMode)settings.emitter = !settings.emitter; break;
    case 11: physics.drop(); break;
    case 12: if(gunMode)setGunMode(false);if (benchmark.running) benchmark.cancel(); else benchmark.begin(); break;
    case 13: CreateDirectoryA("results",nullptr); ShellExecuteA(window,"open","results",nullptr,nullptr,SW_SHOWNORMAL); break;
    case 14: if (settings.paused) dispatchSimulation(false,settings.emitter,currentShot()); break;
    case 15: if(gunMode)player.reset(physics.rabbit);else resetCamera(); break;
    case 16: if(waterRenderer.available){graphics.surface=true;graphics.reference=false;}break;
    case 17: graphics.surface=false;break;
    case 18: graphics.foam=!graphics.foam;break;
    case 19: graphics.warm=!graphics.warm;break;
    case 20: graphics.bloom=!graphics.bloom;break;
    case 21: if(waterRenderer.available){graphics.surface=true;graphics.reference=true;}break;
    case 22: releasePointer();graphics.hud=!graphics.hud;break;
    case 23: case 24:
        if(id==24 && !physics.rabbitAvailable){notice="Rabbit mesh missing. Run launcher with -BunnyMesh.";break;}
        if(gunMode)setGunMode(false);
        settings.scene=id==24?SceneKind::Rabbit:SceneKind::Tank;physics.reset(settings.capacity,settings.scene);resetCamera();
        notice=id==24?"Open floor: fluid spreads freely. No side walls.":"Tank scene reset.";break;
    case 25:if(shooterApp)cycleAmmo(1);else setGunMode(!gunMode);break;
    case 26:settings.paused=false;grabPointer();break;
    case 27:releasePointer();if(animatedWeapon.available)animatedWeapon.cancelInspect(weaponAnimation);else weaponAnimation.reset();weaponAnimation.recoilTime=-1;weaponAnimation.sustainedAmount=0;weaponAnimation.lastFired=-1e9;physics.reset(settings.capacity,SceneKind::Legacy,true,true);player.reset(physics.rabbit);
        player.position=PhVec3(-1.4841f,watergun::eyeHeight,5.5152f);player.yaw=-1.5707963f;player.pitch=-.08f;legacyFly=flyUp=flyDown=flightCancel=false;maxFlightGesture.reset();maxFlightGesture.cancelDown=false;
        hitMarker=weaponKick=0;displayedShots=displayedHits=displayedBlowBursts=0;settings.paused=false;renderState.capture(true);grabPointer();break;
    case 28:releasePointer();PostQuitMessage(0);break;
    case 40:case 41:case 42:case 43:case 44:case 45:selectAmmo(ammoSlot(id-40));break;
    case 80:case 81:case 82:case 83:case 84:case 85:applyQuality(id-80,true);break;
    case 64:case 65:resolutionPercent=std::clamp(resolutionPercent+(id==65?5:-5),10,100);applyGraphics(true);break;
    case 66:case 67:case 68:case 69:case 70:shadowLevel=id-66;applyGraphics(true);break;
    case 71:case 72:renderCap=renderCaps[std::clamp(renderCapIndex()+(id==72?1:-1),0,int(sizeof(renderCaps)/sizeof(renderCaps[0]))-1)];applyGraphics(true);break;
    }
}
void projectShortcutAction(unsigned action){
    if(action==PK_PREV){if(settings.level>0)selectExecutionLevel(settings.level-1);}else if(action==PK_NEXT){if(settings.level<3)selectExecutionLevel(settings.level+1);}
    else if(action==PK_OVERLAY)integratedOverlay.toggle();else if(action==PK_DETAILS)integratedOverlay.details();
}
bool flightKey(unsigned key,bool down){
    if(settings.level!=3 || !gunMode || !mouseGrabbed || settings.paused)return false;
    int action=-1;for(int i=PK_RISE;i<PK_COUNT;++i)if(playkeys::flightMatches(par_shortcut(i),key)){action=i;break;}
    switch(action){
    case PK_RISE:if(down && !flyUp && !legacyFly && fabsf(player.position.y-legacyFloor(player.position)-watergun::eyeHeight)<.05f)player.vertical=legacyJumpSpeed();flyUp=down;break;
    case PK_DESCEND:flyDown=down;break;case PK_BOOST:player.sprint=down;break;
    case PK_CANCEL:flightCancel=down;break;
    case PK_FORWARD:player.forward=down;break;case PK_BACK:player.back=down;break;
    case PK_LEFT:player.left=down;break;case PK_RIGHT:player.right=down;break;
    default:return false;
    }updateMaxFlight(GetTickCount(),(par_shortcut(PK_RISE)&PK_ENABLED)!=0);return true;
}
LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    // Never allow C++ exceptions to cross the Win32 callback boundary.
    try {
        switch (message) {
        case WM_APP+31:if(embeddedParent && !mouseGrabbed)hostCaptureRequested=true;return 0; // own-frame QA capture, no desktop input
        case WM_APP+32:if(wp<4)projectShortcutAction(unsigned(wp));return 0; // the panel forwards its registered F5-F8 actions
        case WM_CLOSE: releasePointer();PostQuitMessage(0); return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        case WM_GETMINMAXINFO: ((MINMAXINFO*)lp)->ptMinTrackSize = {1150,800}; return 0;
        case WM_SIZE: width=std::max(1,int(LOWORD(lp))); height=std::max(1,int(HIWORD(lp))); minimized=wp==SIZE_MINIMIZED;
            if(minimized)releasePointer();else clipPointer();return 0;
        case WM_MOVE:clipPointer();break;
        case WM_ACTIVATEAPP:if(!wp){if(shooterApp)pauseShooter();else releasePointer();}break;
        case WM_KILLFOCUS:if(shooterApp)pauseShooter();else releasePointer();break;
        case WM_SETCURSOR:if(mouseGrabbed && LOWORD(lp)==HTCLIENT){SetCursor(nullptr);return TRUE;}break;
        case WM_INPUT:{RAWINPUT input{};UINT size=sizeof(input);
            if(mouseGrabbed && gunMode && GetRawInputData((HRAWINPUT)lp,RID_INPUT,&input,&size,sizeof(RAWINPUTHEADER))!=UINT(-1) &&
                input.header.dwType==RIM_TYPEMOUSE && !(input.data.mouse.usFlags&MOUSE_MOVE_ABSOLUTE))
                player.look(float(input.data.mouse.lLastX),float(input.data.mouse.lLastY));
            break;}
        case WM_LBUTTONDOWN:
            if(embeddedParent)SetFocus(hwnd);
            if(gunMode && mouseGrabbed){player.fire=true;return 0;}
            for (const auto& b : buttons) if (b.enabled && GET_X_LPARAM(lp)>=b.x && GET_X_LPARAM(lp)<b.x+b.w && GET_Y_LPARAM(lp)>=b.y && GET_Y_LPARAM(lp)<b.y+b.h) { act(b.id); return 0; }
            if(gunMode && !settings.paused && overViewport(GET_X_LPARAM(lp),GET_Y_LPARAM(lp))){grabPointer();player.fire=mouseGrabbed;}
            return 0;
        case WM_LBUTTONUP:player.fire=false;return 0;
        case WM_MBUTTONDOWN:
            if(gunMode)return 0;
            if(overViewport(GET_X_LPARAM(lp),GET_Y_LPARAM(lp))){dragStart=cameraState();dragging=true;SetCapture(hwnd);mouseX=GET_X_LPARAM(lp);mouseY=GET_Y_LPARAM(lp);}return 0;
        case WM_MBUTTONUP: if(gunMode)return 0;dragging=false;ReleaseCapture();return 0;
        case WM_RBUTTONDOWN:if(shooterApp && mouseGrabbed && !settings.paused){if(!player.altPose){player.altPose=true;player.blow=selectedAmmo==watergun::Ammo::Vacuum;
            if(player.blow && vacuumHasAmmo())beginLoadedBlow();else if(animatedWeapon.available)animatedWeapon.beginAlternate(weaponAnimation);}return 0;}if(dragging){restoreCamera(dragStart);dragging=false;ReleaseCapture();}return 0;
        case WM_RBUTTONUP:if(player.altPose && animatedWeapon.available)animatedWeapon.endAlternate(weaponAnimation);player.altPose=player.throwBall=player.blow=player.loadedBlow=false;return 0;
        case WM_CAPTURECHANGED: dragging=false;if(mouseGrabbed)releasePointer();return 0;
        case WM_MOUSEMOVE: {
            int x=GET_X_LPARAM(lp),y=GET_Y_LPARAM(lp);
            if(dragging)moveCamera(float(x-mouseX),float(y-mouseY),(GetKeyState(VK_SHIFT)&0x8000)!=0,(GetKeyState(VK_CONTROL)&0x8000)!=0);
            mouseX=x;mouseY=y;return 0;
        }
        case WM_MOUSEWHEEL:{if(shooterApp && gunMode && mouseGrabbed){
                if(selectedAmmo==watergun::Ammo::Implosion){wheelNotches+=GET_WHEEL_DELTA_WPARAM(wp);int steps=wheelNotches/WHEEL_DELTA;wheelNotches-=steps*WHEEL_DELTA;if(steps)cycleBomb(steps>0?-1:1);return 0;} // wheel up = previous bomb
                float& strength=ammoStrength[size_t(selectedAmmo)];strength=std::clamp(strength+GET_WHEEL_DELTA_WPARAM(wp)/1200.f,.5f,2.f);return 0;}if(gunMode)return 0;POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ScreenToClient(hwnd,&p);if(overViewport(p.x,p.y))zoomCamera(-GET_WHEEL_DELTA_WPARAM(wp)/120.0f*0.16f);return 0;}
        case WM_KEYUP:if(flightKey(unsigned(wp),false))return 0;if(gunMode)player.key(unsigned(wp),false);if(wp==VK_SPACE)flyUp=false;if(wp=='C')flyDown=false;return 0;
        case WM_KEYDOWN:
            {unsigned modifiers=((GetKeyState(VK_MENU)&0x8000)?0x100u:0u)|((GetKeyState(VK_CONTROL)&0x8000)?0x200u:0u)|((GetKeyState(VK_SHIFT)&0x8000)?0x400u:0u);
                int action=playkeys::action(unsigned(wp),modifiers);if(action>=0){if(!(lp&(1L<<30)))projectShortcutAction(unsigned(action));return 0;}}
            if(wp==VK_F11){if(!(lp&(1L<<30)))setFullscreen(!fullscreen);return 0;}
            if (lp & (1L<<30)) return 0;
            if(flightKey(unsigned(wp),true))return 0;
            if(shooterApp && gunMode){
                if(wp>='1' && wp<='6'){selectAmmo(ammoSlot(int(wp-'1')));return 0;}
                if(wp=='G'){if(mouseGrabbed && !settings.paused)grenadePending=true;return 0;}
                if(wp=='I'){if(mouseGrabbed && !settings.paused){if(animatedWeapon.available)animatedWeapon.beginInspect(weaponAnimation);else weaponAnimation.beginInspect();}return 0;}
                if(wp=='E'){if(mouseGrabbed && !settings.paused)usePending=true;return 0;}
                if(wp==VK_F1 || wp==VK_F2){act(wp==VK_F1?1:2);return 0;}
                if(wp==VK_ESCAPE || wp==VK_TAB || wp=='P' || wp=='H'){act(8);return 0;}
                if(wp=='R'){act(27);return 0;}
                if(wp=='F'){if(settings.level!=3){legacyFly=!legacyFly;player.vertical=0;}return 0;}
                if(wp=='C'){flyDown=mouseGrabbed;return 0;}
                if(wp==VK_SPACE){if(mouseGrabbed && !settings.paused){if(legacyFly)flyUp=true;else if(fabsf(player.position.y-legacyFloor(player.position)-watergun::eyeHeight)<.05f)player.vertical=legacyJumpSpeed();}return 0;}
                if(wp=='T' || wp=='J')return 0;
            }
            if(wp=='Q'){act(25);return 0;}
            if(gunMode){
                if(wp==VK_ESCAPE){if(mouseGrabbed)releasePointer();else setGunMode(false);return 0;}
                if(wp==VK_TAB){if(mouseGrabbed)releasePointer();else grabPointer();return 0;}
                if(player.key(unsigned(wp),mouseGrabbed))return 0;
                if(wp==VK_SPACE){if(mouseGrabbed && !settings.paused)player.jump();return 0;}
                if(wp>=VK_NUMPAD0 && wp<=VK_DIVIDE)return 0;
                if(wp==VK_HOME)return 0;
            }
            {bool control=(GetKeyState(VK_CONTROL)&0x8000)!=0,shift=(GetKeyState(VK_SHIFT)&0x8000)!=0;
            if(wp==VK_NUMPAD1 || wp==VK_NUMPAD3 || wp==VK_NUMPAD7){standardView(wp==VK_NUMPAD1?1:wp==VK_NUMPAD3?3:7,control);return 0;}
            if(wp==VK_NUMPAD5){orthographic=!orthographic;return 0;}
            if(wp==VK_NUMPAD9){yaw+=3.14159265f;pitch=-pitch;return 0;}
            if(wp==VK_NUMPAD4 || wp==VK_NUMPAD6){float direction=wp==VK_NUMPAD4?-1.0f:1.0f;
                if(control)moveCamera(direction*40,0,true,false);else if(shift)cameraRoll+=direction*0.2617994f;else yaw+=direction*0.2617994f;return 0;}
            if(wp==VK_NUMPAD2 || wp==VK_NUMPAD8){float direction=wp==VK_NUMPAD2?-1.0f:1.0f;
                if(control)moveCamera(0,direction*40,true,false);else pitch=std::clamp(pitch+direction*0.2617994f,-1.5698f,1.5698f);return 0;}
            if(wp==VK_ADD || wp==VK_SUBTRACT){zoomCamera(wp==VK_ADD?-0.16f:0.16f);return 0;}
            if(wp==VK_DECIMAL || wp==VK_HOME){frameCamera(wp==VK_HOME);return 0;}
            if(wp==VK_SPACE && control){act(22);return 0;}}
            switch(wp) {
            case '1': act(1);break; case '2':act(2);break; case VK_OEM_MINUS:act(3);break;case VK_OEM_PLUS:act(4);break;
            case 'P':case VK_SPACE:act(8);break;case 'R':act(9);break;case 'E':act(10);break;case 'B':act(11);break;
            case 'A':act(12);break;case 'O':act(13);break;case 'N':act(14);break;case 'C':act(15);break;
            case 'V':act(graphics.surface?17:16);break;case 'F':act(18);break;case 'L':act(19);break;case 'G':act(20);break;
            case 'M':act(21);break;
            case 'H':act(22);break;
            case 'T':act(23);break;case 'J':act(24);break;
            case VK_ESCAPE:if(dragging){restoreCamera(dragStart);dragging=false;ReleaseCapture();}else if(benchmark.running)benchmark.cancel();else PostQuitMessage(0);break;
            } return 0;
        }
    } catch(const std::exception& e) {
        releasePointer();
        if(logFile){fprintf(logFile,"UI error: %s\n",e.what());fflush(logFile);}
        MessageBoxA(hwnd,e.what(),"Physics Playground",MB_OK|MB_ICONERROR); PostQuitMessage(1);return 0;
    }
    return DefWindowProcA(hwnd,message,wp,lp);
}
void initializeWindow(HINSTANCE instance, bool visible = true) {
    SetProcessDPIAware();
    WNDCLASSA wc{}; wc.style=CS_OWNDC;wc.lpfnWndProc=windowProc;wc.hInstance=instance;
    wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.lpszClassName="UnhobbleXPlayground";
    wc.hIcon=(HICON)LoadImageA(nullptr,"..\\..\\assets\\branding\\unhobblex.ico",IMAGE_ICON,0,0,LR_LOADFROMFILE|LR_DEFAULTSIZE);
    RegisterClassA(&wc);RECT r{0,0,width,height};AdjustWindowRect(&r,WS_OVERLAPPEDWINDOW,FALSE);
    if(embeddedParent){require(IsWindow(embeddedParent)!=FALSE,"The mini-game host tab has closed.");GetClientRect(embeddedParent,&r);width=std::max(1,int(r.right));height=std::max(1,int(r.bottom));}
    window=CreateWindowA(wc.lpszClassName,shooterApp?"UnhobbleX - Physix / 2014 Rebuilt":"UnhobbleX Physics Playground",embeddedParent?(WS_CHILD|WS_CLIPSIBLINGS|WS_CLIPCHILDREN):WS_OVERLAPPEDWINDOW,
        embeddedParent?0:CW_USEDEFAULT,embeddedParent?0:CW_USEDEFAULT,r.right-r.left,r.bottom-r.top,embeddedParent,nullptr,instance,nullptr);
    require(window!=nullptr,"Cannot create playground window."); dc=GetDC(window);
    PIXELFORMATDESCRIPTOR pfd{};pfd.nSize=sizeof pfd;pfd.nVersion=1;pfd.dwFlags=PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL|PFD_DOUBLEBUFFER;
    pfd.iPixelType=PFD_TYPE_RGBA;pfd.cColorBits=32;pfd.cDepthBits=24;
    int format=ChoosePixelFormat(dc,&pfd);require(format && SetPixelFormat(dc,format,&pfd),"OpenGL pixel format unavailable.");
    context=wglCreateContext(dc);require(context && wglMakeCurrent(dc,context),"Cannot initialize OpenGL.");
    if(visible){RAWINPUTDEVICE mouse{1,2,0,window};rawMouseReady=RegisterRawInputDevices(&mouse,1,sizeof(mouse))!=FALSE;
        if(!rawMouseReady)notice="Raw mouse unavailable; water gun input could not be captured.";}
    for(int i=0;i<3;++i) {
        HFONT font=CreateFontA(i==2?-28:i==1?-20:-15,0,0,0,i?FW_SEMIBOLD:FW_NORMAL,FALSE,FALSE,FALSE,ANSI_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,"Segoe UI");
        HGDIOBJ previous=SelectObject(dc,font);fonts[i]=glGenLists(256);wglUseFontBitmapsA(dc,0,256,fonts[i]);SelectObject(dc,previous);DeleteObject(font);
    }
    unsigned char pixels[32*32*4];
    for(int y=0;y<32;++y) for(int x=0;x<32;++x) {
        float u=(x-15.5f)/15.5f,v=(y-15.5f)/15.5f,d=u*u+v*v;
        float z=sqrtf(std::max(0.0f,1-d)),light=std::clamp(0.42f+0.58f*(-u*0.35f+v*0.45f+z*0.82f),0.0f,1.0f);
        unsigned char* p=pixels+(y*32+x)*4;
        p[0]=p[1]=p[2]=(unsigned char)(255*light);p[3]=(unsigned char)(255*std::clamp((1-d)*12,0.0f,1.0f));
    }
    glGenTextures(1,&particleTexture);glBindTexture(GL_TEXTURE_2D,particleTexture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,32,32,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
    auto swapInterval=(BOOL(WINAPI*)(int))wglGetProcAddress("wglSwapIntervalEXT");if(swapInterval)swapInterval(0);
    waterRenderer.initialize();
    if(visible){ShowWindow(window,SW_SHOW);UpdateWindow(window);if(startFullscreen)setFullscreen(true);}
}
void gunTest(){
    if(!physics.rabbitAvailable)return;
    Settings saved=settings;physics.reset(6000,SceneKind::Rabbit,true);watergun::Player testPlayer;testPlayer.reset(physics.rabbit);
    testPlayer.position=PhVec3(0,watergun::eyeHeight,9);testPlayer.yaw=0;testPlayer.pitch=-.04f;
    PhVec3 hit;require(watergun::raycast(physics.rabbit,testPlayer.position,testPlayer.direction(),hit) && hit.y>1,"Gun aim missed the rabbit mesh.");
    watergun::Shot shot=watergun::aim(testPlayer,physics.rabbit,true);
    std::array<Particle,36> nozzle{};unsigned emitted=watergun::particles(shot,nozzle.data(),36,6000);
    require(emitted==9 && shot.direction.isFinite() && fabsf(shot.direction.magnitude()-1)<.0001f,"Invalid water-gun nozzle.");
    for(unsigned i=0;i<emitted;++i)require(nozzle[i].position.isFinite() && fabsf(nozzle[i].velocity.magnitude()-watergun::jetSpeed)<.001f,"Invalid jet velocity.");
    require(watergun::particles({},nozzle.data(),36,6000)==0 && watergun::particles(shot,nozzle.data(),3,6000)==3,"Gun trigger/capacity guard failed.");
    PhVec3 start=testPlayer.position;testPlayer.forward=true;testPlayer.advance(.05f,physics.rabbit);float straight=(testPlayer.position-start).magnitude();
    testPlayer.position=start;testPlayer.right=true;testPlayer.advance(.05f,physics.rabbit);
    require(fabsf((testPlayer.position-start).magnitude()-straight)<.001f,"Diagonal FPS movement is faster.");
    testPlayer.clear();testPlayer.look(100,100);require(testPlayer.yaw>0 && testPlayer.pitch<-.04f,"FPS mouse look failed.");
    testPlayer.position=start;testPlayer.yaw=0;testPlayer.pitch=0;testPlayer.forward=true;
    for(int i=0;i<100;++i)testPlayer.advance(.02f,physics.rabbit);
    require(testPlayer.position.isFinite() && testPlayer.position.z>-.5f,"FPS player walked through the rabbit.");
    testPlayer.clear();PhVec3 stopped=testPlayer.position;testPlayer.advance(.05f,physics.rabbit);require(testPlayer.position==stopped,"Released FPS input kept moving.");
    testPlayer.jump();for(int i=0;i<180;++i)testPlayer.advance(1.f/60,physics.rabbit);
    require(testPlayer.position.y==watergun::eyeHeight,"FPS jump did not land on the floor.");
    std::vector<uint64_t> reference;physics.mode(false,settings.threads);physics.reset(6000,SceneKind::Rabbit,true);
    physics.step(false);require(physics.count==0,"Water gun scene emitted without a trigger.");
    for(int i=0;i<150;++i){physics.step(false,shot);reference.push_back(physics.hash());}
    unsigned impacts=0;for(unsigned i=0;i<physics.count;++i)if((physics.particles[i].position-hit).magnitude()<1.5f && physics.particles[i].velocity.magnitude()<12)++impacts;
    require(impacts>10,"Water jet did not slow and splash against the rabbit collider.");
    physics.mode(true,settings.threads);physics.reset(6000,SceneKind::Rabbit,true);physics.step(false);simulationWorker.start();
    for(int i=0;i<150;++i){watergun::Shot input=shot;simulationWorker.request(false,input);input.firing=false;simulationWorker.wait();
        require(physics.hash()==reference[i],"Background gun shots changed Off/Exact physics state.");}
    simulationWorker.stop();physics.step(false);require(physics.count<=6000,"Water gun exceeded particle capacity.");
    settings.scene=SceneKind::Rabbit;settings.capacity=6000;CameraState savedCamera=cameraState();Graphics savedGraphics=graphics;
    setGunMode(true,false);require(gunMode && physics.gunPreset && physics.count==0 && !mouseGrabbed,"Gun mode entry failed.");
    scriptedGun=true;settings.paused=true;act(14);scriptedGun=false;require(physics.count==9 && settings.paused,"Paused gun single-step did not emit its shot.");
    act(9);require(physics.count==0 && physics.gunPreset,"Gun reset did not clear water.");
    act(5);require(gunMode && physics.gunPreset && physics.count==0,"Gun capacity reset lost its preset.");
    act(25);require(!gunMode && !physics.gunPreset && yaw==savedCamera.yaw && cameraTarget==savedCamera.target && graphics.reference==savedGraphics.reference && graphics.hud==savedGraphics.hud,"Gun toggle did not restore the orbit camera and graphics.");
    act(25);
    act(23);require(!gunMode && !physics.gunPreset && physics.activeScene==SceneKind::Tank && !mouseGrabbed,"Scene switching did not leave water gun mode.");
    settings=saved;physics.mode(settings.exact,settings.threads);physics.reset(settings.capacity,settings.scene);resetCamera();
    if(logFile){fprintf(logFile,"Water-gun test passed: FPS look/movement/collision/jump, trigger/capacity, rabbit jet impacts (%u), immutable background shots and Off/Exact state parity, preset/reset/scene controls.\n",impacts);fflush(logFile);}
}
void combatTest(){
    if(!physics.rabbitAvailable)return;ensureWeapon();
    require(weaponMesh.sourceVertices>100 && weaponMesh.triangles.size()>600 && weaponMesh.muzzle.z<-1,"Low-poly water pistol geometry was not built.");
    for(const auto& vertex:weaponMesh.triangles)require(vertex.position.isFinite() && vertex.normal.isFinite() && fabsf(vertex.normal.magnitude()-1)<.001f,"Invalid water pistol geometry.");
    Settings saved=settings;physics.mode(true,settings.threads);physics.reset(12000,SceneKind::Rabbit,true,true);
    auto targets=[&]{return std::count_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Target;});};
    require(targets()==6,"FPS range did not create six targets.");
    watergun::Shot bullet;bullet.firing=true;bullet.ammo=watergun::Ammo::Explosive;bullet.origin=PhVec3(8,3,11);bullet.direction=PhVec3(5,1.45f,2)-bullet.origin;bullet.direction.normalize();
    physics.step(false,bullet);require(physics.combat.shots==1 && physics.combat.score>=100 && physics.combat.destroyed>=1 && targets()==5,"Explosive round did not destroy and score a target.");
    require(physics.rockCount()>=12,"Explosive hit did not create debris rocks.");
    for(int i=0;i<250;++i)physics.step(false);require(targets()==6,"Destroyed target did not respawn.");
    watergun::Shot grenade=bullet;grenade.ammo=watergun::Ammo::Implosion;physics.step(false,grenade);
    require(std::any_of(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Grenade;}),"Implosion ammo did not launch a physical grenade.");
    for(int i=0;i<100;++i)physics.step(false);
    require(std::any_of(physics.effects.begin(),physics.effects.end(),[](const shooter::Effect& e){return e.kind==shooter::EffectKind::Implosion;}),"Grenade fuse did not activate an implosion.");
    // A probe away from every obstacle establishes the direction of the real
    // SDK force update, independently of splash/collision differences.
    auto probe=[&]{Particle p{};p.position=PhVec3(13,2,0);p.life=4;PhU32 n=1;auto data=particleData(&p,&n);require(physics.fluid->addParticles(data)==1,"Could not add fluid-force probe.");physics.step(false);};
    physics.reset(12000,SceneKind::Rabbit,true,true);probe();
    physics.spawnBody({13,2,1},{.1f,.1f,.1f},shooter::BodyKind::Debris,{0,0,0},4);
    physics.effects.push_back({shooter::EffectKind::Implosion,{11,2,0},{11,2,0},0,1.8f,9});
    for(int i=0;i<8;++i)physics.step(false);
    require(physics.particles[0].velocity.x<-.1f,"Implosion did not pull actual SPH particles inward.");
    require(physics.boxes.back().actor->getLinearVelocity().x<-.1f,"Implosion did not pull physical debris inward.");
    physics.reset(12000,SceneKind::Rabbit,true,true);probe();physics.explosion({11,2,0},{1,0,0});physics.step(false);
    require(physics.particles[0].velocity.x>.1f,"Explosion did not push actual SPH particles outward.");
    // Gravity bombs: a thrown bomb keeps its type through the fuse and becomes a Gravity field of that type...
    physics.reset(12000,SceneKind::Rabbit,true,true);
    {watergun::Shot thrown=grenade;thrown.bomb=shooter::BombCrush;physics.step(false,thrown);
        require(std::any_of(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Grenade && b.bomb==shooter::BombCrush;}),"A thrown grenade lost its bomb type.");
        for(int i=0;i<100;++i)physics.step(false);
        require(std::any_of(physics.effects.begin(),physics.effects.end(),[](const shooter::Effect& e){return e.kind==shooter::EffectKind::Gravity && e.bomb==shooter::BombCrush;}) && !std::any_of(physics.effects.begin(),physics.effects.end(),[](const shooter::Effect& e){return e.kind==shooter::EffectKind::Implosion;}),"A crush bomb did not become a crush field.");}
    // ...and each field changes the velocity of a body and of an SPH particle the way its name says, compared with plain falling.
    {auto run=[&](int type,PhVec3& body,PhVec3& particle){physics.reset(12000,SceneKind::Rabbit,true,true);probe();
            physics.spawnBody({13,2,1},{.1f,.1f,.1f},shooter::BodyKind::Debris,{0,0,0},4);
            if(type>=0)physics.effects.push_back({shooter::EffectKind::Gravity,{11,2,0},{11,2,0},0,4.f,9.f,0,unsigned(type)});
            for(int i=0;i<8;++i)physics.step(false);body=physics.boxes.back().actor->getLinearVelocity();particle=physics.particles[0].velocity;};
        PhVec3 fallBody,fallParticle,body,particle;run(-1,fallBody,fallParticle);
        run(shooter::BombRepulsor,body,particle);require(body.x>fallBody.x+.5f && particle.x>fallParticle.x+.5f,"Repulsor did not push a body and water outward.");
        run(shooter::BombZeroG,body,particle);require(body.y>fallBody.y+1.5f && particle.y>fallParticle.y+1.5f,"Zero-G did not cancel gravity for a body and water.");
        run(shooter::BombLift,body,particle);require(body.y>fallBody.y+3.5f && particle.y>fallParticle.y+3.5f && body.y>0,"Lift did not reverse gravity for a body and water.");
        run(shooter::BombCrush,body,particle);require(body.y<fallBody.y-3.5f && particle.y<fallParticle.y-3.5f,"Crush did not pull a body and water down harder.");}
    watergun::Player actor;actor.reset(physics.rabbit);watergun::Shot water=watergun::aim(actor,physics.rabbit,true,watergun::Ammo::Water,weaponMesh.muzzle);
    auto input=[&](int step){return step<120?water:step<200?bullet:step<260?grenade:watergun::Shot{};};
    physics.mode(false,settings.threads);physics.reset(12000,SceneKind::Rabbit,true,true);std::vector<uint64_t> reference;
    for(int i=0;i<380;++i){physics.step(false,input(i));reference.push_back(physics.hash());}
    physics.mode(true,settings.threads);physics.reset(12000,SceneKind::Rabbit,true,true);simulationWorker.start();
    for(int i=0;i<380;++i){simulationWorker.request(false,input(i));simulationWorker.wait();require(physics.hash()==reference[i],"Mixed FPS ammo changed synchronous Off/background Exact state.");}
    simulationWorker.stop();
    shooterApp=true;settings.scene=SceneKind::Rabbit;setGunMode(true,false);
    windowProc(window,WM_KEYDOWN,'1',0);require(selectedAmmo==watergun::Ammo::Ball,"FPS ammo key 1 failed.");
    windowProc(window,WM_KEYDOWN,'2',0);require(selectedAmmo==watergun::Ammo::Explosive,"FPS ammo key 2 failed.");
    windowProc(window,WM_KEYDOWN,'3',0);require(selectedAmmo==watergun::Ammo::Water,"FPS ammo key 3 failed.");
    windowProc(window,WM_KEYDOWN,'4',0);require(selectedAmmo==watergun::Ammo::Ice,"FPS ammo key 4 failed.");
    windowProc(window,WM_KEYDOWN,'5',0);require(selectedAmmo==watergun::Ammo::Vacuum,"FPS ammo key 5 failed.");
    windowProc(window,WM_KEYDOWN,'6',0);require(selectedAmmo==watergun::Ammo::Implosion,"FPS ammo key 6 (grenade) failed.");
    act(25);require(gunMode && selectedAmmo==watergun::Ammo::Ball,"FPS Q did not wrap to balls.");
    mouseGrabbed=true;settings.paused=false;weaponAnimation.reset();windowProc(window,WM_KEYDOWN,'I',0);require(weaponAnimation.inspect==WeaponAnimation::InspectOne || weaponAnimation.inspect==WeaponAnimation::InspectTwo,"I did not start an ordinary weapon inspection.");
    windowProc(window,WM_LBUTTONDOWN,0,0);require(weaponAnimation.recoilTime<0,"Recoil began before a physics shot was fired.");weaponAnimation.fire(watergun::Ammo::Ball);windowProc(window,WM_KEYDOWN,'I',0);require(weaponAnimation.inspect>=0 && weaponAnimation.recoilTime>=0,"Shooting then inspecting did not start an overlay.");windowProc(window,WM_LBUTTONUP,0,0);weaponAnimation.reset();mouseGrabbed=false;
    mouseGrabbed=true;settings.paused=false;selectAmmo(watergun::Ammo::Water);weaponAnimation.reset();windowProc(window,WM_RBUTTONDOWN,0,0);
    require(player.altPose && !player.throwBall && !player.blow && weaponAnimation.alternate==WeaponAnimation::AltEnter,"Right click did not start the alternate hand pose without firing balls.");
    windowProc(window,WM_LBUTTONDOWN,0,0);require(currentShot().firing,"Left firing stopped working in the alternate hand pose.");windowProc(window,WM_LBUTTONUP,0,0);
    selectAmmo(watergun::Ammo::Vacuum);require(player.blow && player.altPose,"Vacuum mode did not preserve its right-click blower.");windowProc(window,WM_RBUTTONUP,0,0);
    require(!player.altPose && !player.blow && weaponAnimation.alternate==WeaponAnimation::AltExit,"Right-click release did not return from the alternate pose.");weaponAnimation.reset();selectAmmo(watergun::Ammo::Ball);mouseGrabbed=false;
    mouseGrabbed=true;float strength=ammoStrength[size_t(watergun::Ammo::Ball)];windowProc(window,WM_MOUSEWHEEL,MAKEWPARAM(0,120),0);require(ammoStrength[size_t(watergun::Ammo::Ball)]>strength && ammoStrength[size_t(watergun::Ammo::Water)]==1,"Mouse wheel did not adjust only the selected weapon.");ammoStrength[size_t(watergun::Ammo::Ball)]=strength;mouseGrabbed=false;
    // With the grenade selected the wheel steps through the five gravity bombs instead of changing strength.
    selectAmmo(watergun::Ammo::Implosion);mouseGrabbed=true;gravityBomb=0;wheelNotches=0;
    for(unsigned i=1;i<shooter::BombCount;++i){windowProc(window,WM_MOUSEWHEEL,MAKEWPARAM(0,WORD(-120)),0);require(gravityBomb==i,"Wheel down did not select the next gravity bomb.");}
    windowProc(window,WM_MOUSEWHEEL,MAKEWPARAM(0,WORD(-120)),0);require(gravityBomb==0,"Wheel did not wrap round to the first bomb.");
    windowProc(window,WM_MOUSEWHEEL,MAKEWPARAM(0,120),0);require(gravityBomb==shooter::BombCount-1,"Wheel up did not select the previous bomb.");
    windowProc(window,WM_MOUSEWHEEL,MAKEWPARAM(0,WORD(60)),0);windowProc(window,WM_MOUSEWHEEL,MAKEWPARAM(0,WORD(60)),0);require(gravityBomb==shooter::BombCount-2,"Two half notches did not add up to one step.");
    require(ammoStrength[size_t(watergun::Ammo::Implosion)]==1,"The wheel changed grenade strength instead of the bomb type.");
    {unsigned pickedBomb=gravityBomb;gravityBomb=shooter::BombLift;windowProc(window,WM_KEYDOWN,'G',0);auto lift=currentShot();require(lift.bomb==shooter::BombLift && lift.throwGrenade,"G did not carry the selected bomb type.");gravityBomb=pickedBomb;}
    gravityBomb=0;selectAmmo(watergun::Ammo::Ball);mouseGrabbed=false;
    mouseGrabbed=true;settings.paused=false;windowProc(window,WM_KEYDOWN,'G',0);auto thrown=currentShot();mouseGrabbed=false;require(thrown.throwGrenade && !grenadePending && selectedAmmo==watergun::Ammo::Ball,"G did not queue grenade independently of ammo.");physics.step(false,thrown);require(std::any_of(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Grenade;}),"G did not spawn a physical grenade.");
    pauseShooter();require(settings.paused && !mouseGrabbed,"FPS pause did not release input.");act(26);require(!settings.paused && !mouseGrabbed,"Hidden FPS resume captured desktop input.");
    act(27);require(physics.combatEnabled && physics.combat.score==0 && physics.activeScene==SceneKind::Legacy && physics.curtains.size()==3,"FPS restart did not reset the edited scene.");
    shooterApp=false;setGunMode(false);selectedAmmo=watergun::Ammo::Explosive;settings=saved;
    physics.mode(settings.exact,settings.threads);physics.reset(settings.capacity,settings.scene);resetCamera();
    if(logFile){fprintf(logFile,"FPS test passed: low-poly water pistol, explosive destruction/debris/score/respawn, grenade fuse, real SPH and rigid-body inward/outward forces, 380-step mixed-ammo Off/background Exact state parity, selection/pause/restart controls.\n");fflush(logFile);}
}
#include "legacy_test.inl"
#include "demo_test.inl"
#include "glass_test.inl"
#include "zerog_test.inl"
#include "openfloor_test.inl"
#include "waterfall_test.inl"
#include "debris_test.inl"
#include "features_test.inl"
#include "revision_test.inl"
#include "house_test.inl"
#include "ice_test.inl"
#include "ice_scale_test.inl"
#include "ice_connectivity_test.inl"
#include "deep_floor_test.inl"
#include "player_water_test.inl"
#include "explosive_budget_test.inl"
#include "vacuum_gun_test.inl"
#include "weapon_animation_test.inl"
#include "hurricane_floor_test.inl"
#include "workshop_test.inl"


void selfTest() {
    weaponAnimationTest();vacuumGunTest();hurricaneFloorTest();deepFloorTest();playerWaterTest();iceConnectivityTest();iceScaleTest();explosiveBudgetTest();iceGunTest();navigationTest();houseTest();revisionTest();featureTest();Settings saved=settings;unsigned testedScenes=0;
    for(SceneKind kind:{SceneKind::Tank,SceneKind::Rabbit}){
    if(kind==SceneKind::Rabbit && !physics.rabbitAvailable)continue;
    settings=saved;settings.scene=kind;
    const int originalCapacity=settings.capacity,originalThreads=settings.threads;
    std::vector<uint64_t> reference;
    physics.mode(false,originalThreads);physics.reset(originalCapacity,kind);
    uint64_t seed=physics.hash();unsigned serialParallel=0,exactParallel=0;
    for(int i=0;i<90;++i){physics.step(true);reference.push_back(physics.hash());serialParallel+=physics.parallelThisStep;}
    require(serialParallel==0,"Off unexpectedly ran a parallel collision stage.");
    physics.mode(true,originalThreads);physics.reset(originalCapacity);
    require(physics.hash()==seed,"Reset did not restore initial scene state.");
    for(int i=0;i<90;++i){physics.step(true);require(physics.hash()==reference[i],"Off/Exact state mismatch in self-test.");exactParallel+=physics.parallelThisStep;}
    if(originalThreads>1 && originalCapacity>=6000)require(exactParallel>0,"Exact did not dispatch parallel collision work.");
    // A one-thread Exact run and live switches exercise both paths in one scene.
    physics.mode(true,1);physics.reset(originalCapacity);
    for(int i=0;i<90;++i){physics.step(true);require(physics.parallelThisStep==0,"One-thread mode dispatched helpers.");require(physics.hash()==reference[i],"One-thread state mismatch.");}
    // Moving the caller to a persistent thread must preserve the synchronous
    // reference, including the x87/SSE environment used by this legacy SDK.
    simulationWorker.start();
    for(bool exact:{false,true}){physics.mode(exact,originalThreads);physics.reset(originalCapacity);
        for(int i=0;i<90;++i){simulationWorker.request(true);simulationWorker.wait();require(physics.hash()==reference[i],"Background physics state mismatch.");}}
    simulationWorker.request(true);act(9);require(!simulationWorker.busy() && physics.hash()==seed,"Reset did not wait for background physics.");
    simulationWorker.request(true);act(1);require(!simulationWorker.busy() && !physics.ctl->enabled,"Mode change did not wait for background physics.");
    simulationWorker.stop();
    // Exercise the same dispatch and mode controls used by the live frame loop.
    // Switching must retain the scene, particle state and selected Exact limit.
    settings.threads=originalThreads;physics.reset(originalCapacity);PhScene* sameScene=physics.scene;
    simulationWorker.start();unsigned serialBefore=simulationDispatchStats.serial,asyncBefore=simulationDispatchStats.asynchronous;
    for(int i=0;i<90;++i){bool exact=i%20>=10;act(exact?2:1);
        if(!exact){act(4);require(settings.threads==originalThreads && physics.ctl->threads==1,"Off changed the saved threaded limit.");}
        dispatchSimulation(exact,true);if(!exact)require(!simulationWorker.busy() && simulationDispatchStats.serialThread==GetCurrentThreadId(),"Off left physics on a background thread.");
        simulationWorker.wait();require(physics.scene==sameScene && physics.hash()==reference[i],"Live serial/background switching changed the simulation.");}
    require(simulationDispatchStats.serial-serialBefore==50 && simulationDispatchStats.asynchronous-asyncBefore==40,"Live dispatcher chose the wrong scheduling path.");
    simulationWorker.stop();
    settings.exact=true;settings.threads=originalThreads;physics.mode(true,originalThreads);
    act(1);require(!physics.ctl->enabled,"Off control failed.");
    act(2);require(physics.ctl->enabled && !physics.ctl->effects_mode,"Exact control failed.");
    act(8);require(settings.paused,"Pause control failed.");unsigned before=physics.stepNumber;
    act(14);require(physics.stepNumber==before+1 && settings.paused,"Single-step failed.");
    act(10);require(!settings.emitter,"Emitter control failed.");
    size_t boxCount=physics.boxes.size();act(11);require(physics.boxes.size()==boxCount+1,"Drop cube failed.");
    for(int i=0;i<180;++i){if(i%30==0)act(i%60?1:2);physics.step(false);physics.hash();}
    act(9);require(physics.hash()==seed,"Reset after interaction changed the seed.");
    act(5);require(settings.capacity==6000 && physics.count==physics.seed.size() && physics.baseCapacity==6000,"Particle capacity control failed.");
    act(7);require(settings.capacity==24000 && physics.count==physics.seed.size() && physics.baseCapacity==24000,"Large particle capacity control failed.");
    for(int i=0;i<60;++i){physics.step(true);physics.hash();}
    SceneKind beforeScene=physics.activeScene;benchmark.running=true;act(beforeScene==SceneKind::Tank?24:23);benchmark.running=false;
    require(physics.activeScene==beforeScene,"Benchmark allowed a scene change.");
    if(kind==SceneKind::Rabbit){
        physics.reset(originalCapacity,kind);require(physics.boxes.empty() && physics.scene->getNbActors()==2,"Rabbit scene must contain only an infinite floor and the rabbit.");
        Particle probe{};probe.position=PhVec3(9,2,0);probe.velocity=PhVec3(2,0,0);probe.life=4;PhU32 n=1;
        PhParticleData data=particleData(&probe,&n);require(physics.fluid->addParticles(data)==1,"Could not create open-floor probe.");
        for(int i=0;i<120;++i){physics.step(false);physics.hash();}
        bool outside=false;for(PhU32 i=0;i<physics.count;++i){const auto& p=physics.particles[i];if(p.position.x>8 && p.position.y>=-0.05f && p.position.y<0.5f)outside=true;}
        require(outside,"Fluid did not travel and collide with the floor outside the tank bounds.");
    }
    if(logFile){fprintf(logFile,"Scene self-test passed: %s; synchronous/background Off/Exact/one-thread states, legacy solver SSE disabled, 90 live serial/background mode switches without reset, saved thread limit, reset, controls, capacity, benchmark scene guard. Parallel collision calls: %u.\n",sceneName(kind),exactParallel);fflush(logFile);}
    ++testedScenes;
    }
    if(physics.rabbitAvailable){act(24);require(physics.activeScene==SceneKind::Rabbit,"Rabbit scene selector failed.");act(23);require(physics.activeScene==SceneKind::Tank,"Tank scene selector failed.");}
    settings=saved;physics.mode(settings.exact,settings.threads);physics.reset(settings.capacity,settings.scene);gunTest();combatTest();legacyTest();demoStationTest();glassTest();glassRabbitTest();zeroGravityTest();glassSettleTest();glassRabbitSettleTest();openFloorTest();workshopTest();waterfallTest();debrisRockTest();vacuumThinningTest();debrisTest();projectShortcutTest();
    if(logFile){fprintf(logFile,"Self-test passed for %u scene(s), including Blender camera navigation and open-floor probe when rabbit assets are available.\n",testedScenes);fflush(logFile);}
}
int parseInt(const wchar_t* value,int low,int high) {
    wchar_t* end=nullptr;long result=wcstol(value,&end,10);
    require(end && end!=value && !*end && result>=low && result<=high,"Invalid numeric option."); return int(result);
}
#include "legacy_graphics_test.inl"
} // namespace

int WINAPI WinMain(HINSTANCE instance,HINSTANCE,LPSTR,int) {
    weaponAnimation.randomState^=GetTickCount();
    int result=0;bool headless=false,startBenchmark=false,test=false,graphicsTest=false,workshopOnly=false,startGun=false,startShooter=false,lab=false,profileDemos=false,profileGlass=false,profileDebris=false,profileDebrisFull=false,profileWater=false,waterBenchmark=false;
    try {
        char executable[MAX_PATH];GetModuleFileNameA(nullptr,executable,MAX_PATH);char* slash=strrchr(executable,'\\');
        require(slash!=nullptr,"Cannot locate playground.");*slash=0;require(SetCurrentDirectoryA(executable)!=0,"Cannot select playground directory.");
        SYSTEM_INFO info;GetSystemInfo(&info);int limit=std::min(32,int(info.dwNumberOfProcessors));
        settings.threads=std::min(limit,info.dwNumberOfProcessors==16?12:8);
        int argc=0;wchar_t** argv=CommandLineToArgvW(GetCommandLineW(),&argc);require(argv!=nullptr,"Cannot parse command line.");
        try {
            for(int i=1;i<argc;++i) {
                std::wstring arg=argv[i];
                if(arg==L"--headless"){headless=true;startBenchmark=true;}
                else if(arg==L"--benchmark")startBenchmark=true;
                else if(arg==L"--preview"){preview=true;headless=true;}
                else if(arg==L"--self-test"){test=true;headless=true;}
                else if(arg==L"--graphics-test"){graphicsTest=true;headless=true;}
                else if(arg==L"--workshop-test"){workshopOnly=true;headless=true;}
                else if(arg==L"--profile-demos")profileDemos=true;
                else if(arg==L"--profile-debris")profileDebris=true;
                else if(arg==L"--profile-water"){profileDebris=true;profileWater=true;}
                // The fixed comparison run: Max, aim 20 degrees down, twenty seconds of water gun, no warmup.
                else if(arg==L"--water-benchmark"){profileDebris=profileWater=waterBenchmark=true;frameProfile.seconds=20;headless=true;settings.level=3;settings.exact=true;settings.warmup=0;}
                else if(arg==L"--profile-debris-full"){profileDebris=true;profileDebrisFull=true;}
                else if(arg==L"--profile-glass"){profileGlass=profileDemos=true;}
                else if(arg==L"--water-gun")startGun=true;
                else if(arg==L"--shooter")startShooter=true;
                else if(arg==L"--fullscreen")startFullscreen=true;
                else if(arg==L"--lab")lab=true;
                else if(arg==L"--legacy-off"){settings.exact=false;settings.level=0;}
                else if(arg==L"--no-foam")graphics.foam=false;
                else if(arg==L"--no-bloom")graphics.bloom=false;
                else if(arg==L"--no-hud")graphics.hud=false;
                else {
                    require(i+1<argc,"Missing option value.");const wchar_t* value=argv[++i];
                    if(arg==L"--particles")settings.capacity=parseInt(value,1000,30000);
                    else if(arg==L"--mode"){settings.level=parseInt(value,0,3);settings.exact=settings.level>0;}
                    else if(arg==L"--physics-hz"){forcedStepHertz=parseInt(value,30,120);require(forcedStepHertz==30 || forcedStepHertz==60 || forcedStepHertz==120,"Physics rate must be 30, 60 or 120.");}
                    else if(arg==L"--parent-window"){wchar_t* end=nullptr;unsigned long long handle=_wcstoui64(value,&end,10);require(handle && end && !*end,"Invalid host window.");embeddedParent=(HWND)(uintptr_t)handle;}
                    else if(arg==L"--threads"){int n=parseInt(value,0,32);if(n)settings.threads=std::min(n,limit);}
                    else if(arg==L"--steps")settings.steps=parseInt(value,1,10000);
                    else if(arg==L"--warmup")settings.warmup=parseInt(value,0,10000);
                    else if(arg==L"--profile-seconds"){frameProfile.seconds=parseInt(value,1,60);headless=true;}
                    else if(arg==L"--ammo"){require(!wcscmp(value,L"balls") || !wcscmp(value,L"explosive") || !wcscmp(value,L"water") || !wcscmp(value,L"implosion") || !wcscmp(value,L"ice") || !wcscmp(value,L"vacuum"),"Ammo must be balls, explosive, water, implosion, ice, or vacuum.");
                        selectedAmmo=!wcscmp(value,L"balls")?watergun::Ammo::Ball:!wcscmp(value,L"water")?watergun::Ammo::Water:!wcscmp(value,L"implosion")?watergun::Ammo::Implosion:!wcscmp(value,L"ice")?watergun::Ammo::Ice:!wcscmp(value,L"vacuum")?watergun::Ammo::Vacuum:watergun::Ammo::Explosive;}
                    else if(arg==L"--scene"){require(!wcscmp(value,L"tank") || !wcscmp(value,L"rabbit") || !wcscmp(value,L"legacy"),"Scene must be tank, rabbit or legacy.");settings.scene=!wcscmp(value,L"legacy")?SceneKind::Legacy:!wcscmp(value,L"rabbit")?SceneKind::Rabbit:SceneKind::Tank;}
                    else if(arg==L"--render"){require(!wcscmp(value,L"flex") || !wcscmp(value,L"water") || !wcscmp(value,L"particles"),"Render mode must be flex, water or particles.");graphics.surface=wcscmp(value,L"particles")!=0;graphics.reference=!wcscmp(value,L"flex");}
                    else if(arg==L"--quality")qualityOverride=parseInt(value,0,3);
                    else if(arg==L"--lighting"){require(!wcscmp(value,L"studio") || !wcscmp(value,L"sunset"),"Lighting must be studio or sunset.");graphics.warm=!wcscmp(value,L"sunset");}
                    else throw std::runtime_error("Unknown command line option.");
                }
            }
        } catch(...){LocalFree(argv);throw;}LocalFree(argv);
        // Background validation must not replace an interactive game's log.
        if(headless){CreateDirectoryA("results",nullptr);char path[180];sprintf(path,"results\\diagnostic-%lu-%lu.log",GetTickCount(),GetCurrentProcessId());logFile=fopen(path,"w");}
        else logFile=fopen("playground.log","w");
        shooterApp=!lab && !test && !graphicsTest && !startBenchmark;
        require(!profileDemos || (frameProfile.seconds>0 && shooterApp),"Demo profiling requires a hidden shooter live profile.");
        if(startShooter)require(shooterApp,"Shooter and lab/physics diagnostic modes are separate runs.");
        if(shooterApp)startGun=true;
        if(startGun){require(!startBenchmark,"Water gun mode cannot run an A/B benchmark.");settings.scene=shooterApp?SceneKind::Legacy:SceneKind::Rabbit;}
        interactiveSession=!headless;if(qualityOverride>=0 || headless || test || graphicsTest || startBenchmark || lab)applyQuality(qualityOverride>=0?qualityOverride:3);else loadGraphics();
        physics.initialize(settings.threads);physics.mode(settings.exact,settings.threads);physics.executionLevel=settings.level;physics.reset(settings.capacity,settings.scene);resetCamera();
        if(startGun && !test && !graphicsTest){setGunMode(true,false);scriptedGun=headless;}
        // Live explosive fire at the arena floor, so debris cost is measured under load.
        if(profileDebris){require(frameProfile.seconds>0 && shooterApp,"Debris profiling requires a hidden shooter live profile.");selectAmmo(watergun::Ammo::Explosive);setGunMode(true,false);scriptedGun=true;player.yaw=1.5707963f;player.pitch=-.4f;
            if(profileDebrisFull){uint32_t seed=11;while(physics.rockCount()<physics.rockLimit()){physics.debris(PhVec3(-12+shooter::random(seed)*30,1,-6+shooter::random(seed)*24),{0,1,0},8);if(physics.rockCount()%800==0)physics.step(false);}}
            frameProfile.rockCost=true;}
        if(profileWater){selectAmmo(watergun::Ammo::Water);player.pitch=waterBenchmark?-20.f*3.14159265f/180.f:-.5f;if(waterBenchmark && !forcedStepHertz)forcedStepHertz=60;}
        if(profileDemos){selectAmmo(watergun::Ammo::Explosive);scriptedGun=false;for(unsigned station=0;station<demos::Count;++station){for(int i=0;i<15;++i)physics.step(false);physics.step(false,demoSwitchShot(station));}
            player.position=PhVec3(-23,11,11);PhVec3 d=PhVec3(-38,2,11)-player.position;player.yaw=atan2f(d.x,-d.z);player.pitch=atan2f(d.y,sqrtf(d.x*d.x+d.z*d.z));}
        if(headless || embeddedParent)SetPriorityClass(GetCurrentProcess(),BELOW_NORMAL_PRIORITY_CLASS);
        if(test)selfTest();
        else if(workshopOnly){workshopTest();physics.reset(settings.capacity,SceneKind::Legacy,true,true);settings.paused=true;initializeWindow(instance,false);workshopGraphicsTest();}
        else if(preview || graphicsTest) {
            for(int i=0;i<settings.steps;++i)physics.step(settings.emitter,currentShot());
            settings.paused=true;initializeWindow(instance,false);
            if(graphicsTest){
                skyGraphicsTest();iceGraphicsTest();extensionGroundGraphicsTest();
                require(waterRenderer.available,"Graphics self-test requires the water renderer; see playground.log.");
                float minDensity=1e30f,maxDensity=0,meanDensity=0;
                for(PhU32 i=0;i<physics.count;++i){float d=physics.particles[i].density;minDensity=std::min(minDensity,d);maxDensity=std::max(maxDensity,d);meanDensity+=d;}
                if(logFile)fprintf(logFile,"Particle density min/mean/max: %.3f / %.3f / %.3f\n",minDensity,meanDensity/std::max(1u,physics.count),maxDensity);
                uint64_t state=physics.hash();Graphics saved=graphics;preview=true;std::array<uint64_t,5> sceneImages{};
                for(int mode=0;mode<5;++mode){
                    graphics.surface=mode!=3;graphics.reference=mode==0;graphics.warm=mode==2;graphics.foam=mode!=4;graphics.bloom=mode!=4;
                    captureName=mode==0?"preview-flex.bmp":mode==1?"preview-water.bmp":mode==2?"preview-sunset.bmp":mode==3?"preview-particles.bmp":"preview-clean.bmp";
                    for(int frame=0;frame<4;++frame)render();
                    sceneImages[mode]=captureSceneHash;
                    require(glGetError()==GL_NO_ERROR,"OpenGL error in graphics self-test.");
                    require(physics.hash()==state,"Rendering changed physics state.");
                }
                require(sceneImages[0]!=sceneImages[1] && sceneImages[1]!=sceneImages[2] && sceneImages[1]!=sceneImages[3] && sceneImages[1]!=sceneImages[4],"Visual modes did not change the rendered scene.");
                waterRenderer.visuals.validate(renderState.particles.data());
                require(waterRenderer.resize(640,480) && waterRenderer.resize(width-330,height-130),"Graphics resize test failed.");
                CameraState savedCamera=cameraState();navigationTest();
                graphics.reference=true;graphics.surface=true;
                yaw=-0.8f;pitch=0.3f;distance=16;captureName="preview-orbit.bmp";for(int frame=0;frame<4;++frame)render();
                uint64_t perspectiveImage=captureSceneHash;
                for(int axis:{1,3,7}){restoreCamera(savedCamera);standardView(axis,false);
                    captureName=axis==1?"preview-front.bmp":axis==3?"preview-right.bmp":"preview-top.bmp";
                    for(int frame=0;frame<4;++frame)render();
                    require(captureSceneHash!=perspectiveImage && glGetError()==GL_NO_ERROR,"Orthographic axis render failed.");}
                uint64_t topImage=captureSceneHash;graphics.reference=false;captureName="preview-ortho-water.bmp";
                for(int frame=0;frame<4;++frame)render();
                require(captureSceneHash!=topImage && glGetError()==GL_NO_ERROR,"Orthographic water render failed.");
                moveCamera(35,15,true,false);zoomCamera(-0.16f);captureName="preview-pan.bmp";render();
                // Cover the sphere fallback's orthographic depth/thickness too.
                bool hadEllipsoids=waterRenderer.visuals.available;waterRenderer.visuals.available=false;waterRenderer.shadowReady=false;
                captureName="preview-ortho-spheres.bmp";render();waterRenderer.visuals.available=hadEllipsoids;waterRenderer.shadowReady=false;
                restoreCamera(savedCamera);graphics.reference=true;
                require(physics.hash()==state && glGetError()==GL_NO_ERROR,"Camera render test failed.");
                waterRenderer.visuals.available=false;waterRenderer.shadowReady=false;
                captureName="preview-spheres.bmp";render();waterRenderer.visuals.available=hadEllipsoids;waterRenderer.shadowReady=false;
                require(physics.hash()==state && glGetError()==GL_NO_ERROR,"Sphere reconstruction fallback failed.");
                waterRenderer.available=false;captureName="preview-basic.bmp";render();waterRenderer.available=true;
                require(glGetError()==GL_NO_ERROR && physics.hash()==state,"Basic renderer fallback test failed.");
                graphics.reference=true;graphics.surface=true;graphics.hud=false;captureName="preview-presentation.bmp";for(int frame=0;frame<4;++frame)render();
                graphics.hud=true;
                require(glGetError()==GL_NO_ERROR && physics.hash()==state,"Presentation render test failed.");
                graphics=saved;captureName="preview.bmp";for(int frame=0;frame<4;++frame)render();
                for(int frame=0;frame<24;++frame){physics.step(true);uint64_t liveState=physics.hash();render();require(physics.hash()==liveState,"Live renderer changed physics state.");}
                waterRenderer.visuals.validate(renderState.particles.data());
                require(glGetError()==GL_NO_ERROR,"Live visual reconstruction update failed.");
                // Render while the CPU writes the next step, then compare with
                // a synchronous reference to catch accidental SDK/render sharing.
                physics.reset(settings.capacity);std::vector<uint64_t> liveReference;
                for(int frame=0;frame<24;++frame){physics.step(true);liveReference.push_back(physics.hash());}
                physics.reset(settings.capacity);renderState.capture(true);simulationWorker.start();
                captureName="preview-async.bmp";
                for(int frame=0;frame<24;++frame){simulationWorker.request(true);render();simulationWorker.wait();
                    require(physics.hash()==liveReference[frame],"Concurrent rendering changed physics state.");render();}
                waterRenderer.visuals.validate(renderState.particles.data());require(glGetError()==GL_NO_ERROR,"Background snapshot rendering failed.");
                if(physics.rabbitAvailable){SceneKind original=settings.scene;act(original==SceneKind::Tank?24:23);physics.step(true);
                    uint64_t switchedState=physics.hash();captureName="preview-switched.bmp";render();require(physics.hash()==switchedState && glGetError()==GL_NO_ERROR,"Scene-switch render failed.");
                    waterRenderer.visuals.validate(renderState.particles.data());simulationWorker.request(true);act(original==SceneKind::Tank?23:24);
                    require(!simulationWorker.busy(),"Scene switch did not wait for background physics.");physics.step(true);render();}
                simulationWorker.stop();
                if(physics.rabbitAvailable){
                    SceneKind original=settings.scene;if(original!=SceneKind::Rabbit)act(24);
                    setGunMode(true,false);scriptedGun=false;captureName="preview-gun-ready.bmp";render();uint64_t emptyGun=physics.hash();
                    require(!mouseGrabbed && gunMode && physics.count==0 && glGetError()==GL_NO_ERROR,"Empty first-person render failed.");
                    player.forward=player.fire=true;windowProc(window,WM_KILLFOCUS,0,0);
                    require(!player.forward && !player.fire && !mouseGrabbed,"FPS focus loss did not clear input.");
                    require(physics.hash()==emptyGun,"FPS input/rendering changed the physics state.");
                    scriptedGun=true;for(int i=0;i<180;++i)physics.step(false,currentShot());
                    uint64_t gunState=physics.hash();captureName="preview-watergun.bmp";for(int frame=0;frame<4;++frame)render();
                    require(gunState==physics.hash() && glGetError()==GL_NO_ERROR,"First-person water render changed physics.");
                    waterRenderer.visuals.validate(renderState.particles.data());
                    simulationWorker.start();for(int frame=0;frame<12;++frame){simulationWorker.request(false,currentShot());render();simulationWorker.wait();}
                    scriptedGun=false;simulationWorker.stop();setGunMode(false);if(original!=SceneKind::Rabbit)act(23);
                    require(!gunMode && !mouseGrabbed && physics.activeScene==original,"First-person view did not restore the selected scene.");
                    if(logFile)fprintf(logFile,"Water-gun graphics passed: empty/spraying FPS view, focus-loss input clear, concurrent CPU shots, orbit/scene restoration; hidden run never captured desktop input.\n");
                }
                if(physics.rabbitAvailable){
                    SceneKind original=settings.scene;if(original!=SceneKind::Rabbit)act(24);
                    shooterApp=true;setGunMode(true,false);std::array<uint64_t,4> images{};
                    for(int mode=0;mode<4;++mode){physics.reset(settings.capacity,SceneKind::Rabbit,true,true);player.reset(physics.rabbit);selectAmmo(watergun::Ammo(mode));scriptedGun=true;
                        if(mode<=1){PhVec3 d=PhVec3(5,1.45f,2)-player.position;player.yaw=atan2f(d.x,-d.z);player.pitch=atan2f(d.y,sqrtf(d.x*d.x+d.z*d.z));}
                        for(int step=0;step<(mode==3?300:120);++step)physics.step(false,currentShot());
                        uint64_t weaponState=physics.hash();captureName=mode==0?"shooter-balls.bmp":mode==1?"shooter-explosive.bmp":mode==2?"shooter-water.bmp":"shooter-implosion.bmp";
                        for(int frame=0;frame<4;++frame)render();images[mode]=captureSceneHash;
                        require(physics.hash()==weaponState && glGetError()==GL_NO_ERROR,"FPS model/weapon rendering changed simulation state.");
                        if(mode==2)waterRenderer.visuals.validate(renderState.particles.data());
                    }
                    require(images[0]!=images[1] && images[1]!=images[2] && images[2]!=images[3],"FPS weapon modes rendered the same scene.");
                    require(animatedWeapon.available,"Animated weapon was not loaded for graphics testing.");weaponAnimation.reset();weaponAnimation.fire();weaponAnimation.advance(1.f,false,true);weaponAnimation.inspect=WeaponAnimation::InspectOne;weaponAnimation.inspectTime=0;weaponAnimation.advance(2.f,false,true);
                    captureName="weapon-inspect-shooting.bmp";for(int frame=0;frame<4;++frame)render();uint64_t inspectImage=captureSceneHash;
                    weaponAnimation.fire();weaponAnimation.advance(.12f,false,true);captureName="weapon-inspect-shooting-overlay.bmp";for(int frame=0;frame<4;++frame)render();
                    require(weaponAnimation.inspect==WeaponAnimation::InspectOne && captureSceneHash!=inspectImage && glGetError()==GL_NO_ERROR,"Weapon recoil did not render over the inspection.");weaponAnimation.reset();
                    captureName="weapon-right-click-base.bmp";for(int frame=0;frame<4;++frame)render();uint64_t normalPose=captureSceneHash;
                    animatedWeapon.beginAlternate(weaponAnimation);weaponAnimation.advance(1.f,false,true);captureName="weapon-right-click-held.bmp";for(int frame=0;frame<4;++frame)render();
                    require(captureSceneHash!=normalPose && glGetError()==GL_NO_ERROR,"Right-click pose did not render.");
                    animatedWeapon.endAlternate(weaponAnimation);weaponAnimation.advance(2.f,false,true);captureName="weapon-right-click-returned.bmp";for(int frame=0;frame<4;++frame)render();
                    require(captureSceneHash==normalPose && glGetError()==GL_NO_ERROR,"Right-click pose did not return to rest.");weaponAnimation.reset();
                    selectAmmo(watergun::Ammo::Vacuum);mouseGrabbed=true;player.fire=false;captureName="weapon-vacuum-inactive.bmp";for(int frame=0;frame<4;++frame)render();uint64_t idleVacuum=captureSceneHash;
                    player.fire=true;captureName="weapon-vacuum-active.bmp";for(int frame=0;frame<4;++frame)render();
                    require(captureSceneHash!=idleVacuum && glGetError()==GL_NO_ERROR,"Vacuum cone did not appear at the animated muzzle.");uint64_t suctionImage=captureSceneHash;
                    player.fire=false;player.blow=true;weaponAnimation.clock+=.3;captureName="weapon-blower-active.bmp";for(int frame=0;frame<4;++frame)render();
                    require(captureSceneHash!=idleVacuum && captureSceneHash!=suctionImage && glGetError()==GL_NO_ERROR,"Blower cone did not render its outward animation.");player.blow=false;mouseGrabbed=false;
                    int savedResolution=resolutionPercent;resolutionPercent=10;applyGraphics();captureName="shooter-resolution-10.bmp";for(int frame=0;frame<4;++frame)render();
                    require(waterRenderer.width==std::max(1,int((graphics.hud?width-330:width)*.1f+.5f)) && glGetError()==GL_NO_ERROR,"10 percent scene and weapon rendering failed.");
                    resolutionPercent=savedResolution;applyGraphics();captureName="shooter-concurrent.bmp";
                    simulationWorker.start();for(int step=0;step<64;++step){selectedAmmo=watergun::Ammo((step/16)%4);
                        simulationWorker.request(false,currentShot());render();simulationWorker.wait();physics.hash();}
                    simulationWorker.stop();scriptedGun=false;
                    {int oldLevel=settings.level;double previous=recentStepMS(physics);require(previous>0,"No physics timing for mode-change overlay test.");
                        selectExecutionLevel(oldLevel==0?1:0);integratedOverlay.refresh=0;render();require(pg_overlay_step_ms==previous,"Physics FPS disappeared on mode change.");
                        for(int i=0;i<8;++i)physics.step(false);renderState.capture();integratedOverlay.refresh=0;render();require(pg_overlay_step_ms==recentStepMS(renderState) && pg_overlay_step_ms>0,"Physics FPS did not update after the new mode stepped.");selectExecutionLevel(oldLevel);}
                    // Grenade ammo with each gravity bomb type: the HUD names the bomb and its field is drawn in front of the player.
                    selectAmmo(watergun::Ammo::Implosion);mouseGrabbed=true;settings.paused=false;
                    for(unsigned bomb=shooter::BombRepulsor;bomb<shooter::BombCount;++bomb){gravityBomb=bomb;physics.effects.clear();
                        PhVec3 centre=player.position+player.direction()*10.f;physics.effects.push_back({shooter::EffectKind::Gravity,centre,centre,.7f,shooter::bombDuration(bomb),shooter::bombRadius(bomb),0,bomb});
                        renderState.capture(true);captureName=std::string("shooter-bomb-")+shooter::bombName(bomb)+".bmp";for(int frame=0;frame<4;++frame)render();
                        require(glGetError()==GL_NO_ERROR,"A gravity bomb field did not render.");}
                    physics.effects.clear();renderState.capture(true);selectAmmo(watergun::Ammo::Ball);gravityBomb=0;mouseGrabbed=false;
                    pauseShooter();menuPreview=true;captureName="shooter-menu.bmp";render();menuPreview=false;
                    require(std::any_of(buttons.begin(),buttons.end(),[](const Button& b){return b.id==26;}) && !mouseGrabbed,"FPS pause menu did not expose a safe resume control.");
                    act(73);menuPreview=true;captureName="shooter-menu-dropdown.bmp";render();menuPreview=false;
                    require(menuDropdown==1 && std::count_if(buttons.begin(),buttons.end(),[](const Button& b){return b.id>=80 && b.id<=85;})==6 && buttons.front().id>=80 && buttons.front().id<=85,"The quality dropdown did not list its four presets first.");
                    act(73);require(menuDropdown==0,"The quality dropdown did not close again.");
                    act(74);menuPreview=true;captureName="shooter-menu-shadow-dropdown.bmp";render();menuPreview=false;
                    require(menuDropdown==2 && std::count_if(buttons.begin(),buttons.end(),[](const Button& b){return b.id>=66 && b.id<=70;})==5 && buttons.front().id>=66 && buttons.front().id<=70,"The shadow dropdown did not list its five choices on top.");
                    act(74);require(menuDropdown==0,"The shadow dropdown did not close again.");
                    {int savedCap=renderCap,savedLevel=settings.level;renderCap=0;selectExecutionLevel(3);menuPreview=true;captureName="shooter-menu-max-nolimit.bmp";render();menuPreview=false;renderCap=savedCap;selectExecutionLevel(savedLevel);}
                    for(int level=0;level<4;++level)require(!menuModeNote(level).empty(),"A mode has no description in the menu.");
                    menuForceScale=1.f;menuPreview=true;captureName="shooter-menu-full-size.bmp";render();menuPreview=false;require(menuScale==1.f,"The full-size menu was not drawn.");menuForceScale=0;
                    {const int savedLevel=settings.level;selectExecutionLevel(0);projectShortcutAction(PK_DETAILS);integratedOverlay.refresh=0;captureName="overlay-crippled-full.bmp";render();projectShortcutAction(PK_DETAILS);selectExecutionLevel(savedLevel);}
                    {const int savedW=width,savedH=height;const int sizes[2][2]={{1195,730},{900,600}};const char* const names[2]={"shooter-menu-tab-size.bmp","shooter-menu-small.bmp"};
                        for(int i=0;i<2;++i){width=sizes[i][0];height=sizes[i][1];menuPreview=true;captureName=names[i];render();menuPreview=false;
                            require(menuScale>=.55f && menuScale<=1.f && menuLeft>=0 && menuLeft+760*menuScale<=float(width) && menuScale==.8f,"The pause menu did not fit a smaller window.");}
                        width=savedW;height=savedH;}
                    act(29);menuPreview=true;captureName="shooter-menu-controls.bmp";render();menuPreview=false;
                    require(menuControls && !std::any_of(buttons.begin(),buttons.end(),[](const Button& b){return b.id==1;}) && std::any_of(buttons.begin(),buttons.end(),[](const Button& b){return b.id==29;}),"The controls sheet did not replace the settings columns.");
                    act(29);require(!menuControls,"Back did not return to the settings columns.");
                    {RECT before;GetWindowRect(window,&before);setFullscreen(true);RECT full;GetWindowRect(window,&full);MONITORINFO monitor{sizeof(MONITORINFO)};GetMonitorInfo(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor);
                    require(fullscreen && !(GetWindowLong(window,GWL_STYLE)&WS_CAPTION) && EqualRect(&full,&monitor.rcMonitor),"Full screen did not cover the monitor without a frame.");
                    setFullscreen(false);RECT after;GetWindowRect(window,&after);require(!fullscreen && (GetWindowLong(window,GWL_STYLE)&WS_CAPTION) && EqualRect(&before,&after),"Leaving full screen did not restore the window.");}
                    require(((animatedWeapon.available && !animatedWeapon.parts.empty() && (animatedWeapon.parts[0].list[0] || animatedWeapon.parts[0].list[1])) || weaponMesh.displayList!=0 || weaponMesh.linearList!=0) && glGetError()==GL_NO_ERROR,"Water pistol was not cached/rendered.");
                    shooterApp=false;setGunMode(false);if(original!=SceneKind::Rabbit)act(23);
                    if(logFile)fprintf(logFile,"FPS graphics passed: authored OBJ view model, four distinct ammo modes, arena/effects/HUD, concurrent ammo switching, pause menu and safe input release.\n");
                }
                legacyGraphicsTest();
                if(logFile){fprintf(logFile,"Graphics test passed: distinct opaque/water/sunset/particle/clean images, ellipsoid validation, Blender orbit/pan/zoom and orthographic views, framebuffer resize, sphere/basic fallbacks, concurrent snapshot rendering; physics state unchanged. GPU scene %.3f ms.\n",waterRenderer.gpuMS);fflush(logFile);}
            }else for(int frame=0;frame<4;++frame)render();
        } else if(headless && !frameProfile.seconds) {
            benchmark.begin();
            while(benchmark.running)benchmark.tick();
        } else {
            if(startBenchmark)benchmark.begin();
            if(frameProfile.seconds)for(int i=0;i<settings.warmup;++i)physics.step(settings.emitter,currentShot());
            if(profileGlass){for(unsigned panel=0;panel<4;++panel){for(int i=0;i<15;++i)physics.step(false);physics.step(false,glassBullet(panel));}
                require(physics.brokenGlass==15,"Glass profile did not fracture all four panes.");}
            initializeWindow(instance,!frameProfile.seconds);
            if(frameProfile.seconds){for(int i=0;i<4;++i)render();glFinish();frameProfile.begin();}
            renderState.capture(true);simulationWorker.start();FrameWaiter frameWaiter;unsigned seenCompletion=simulationWorker.completed.load();
            double nextStep=now(),lastFrame=now(),nextFrame=now(),lastInput=now(),renderBusyMS=0,stepLateMS=0;MSG message{};bool quit=false,hostReady=false;
            while(!quit) {
                while(PeekMessageA(&message,nullptr,0,0,PM_REMOVE)) {
                    if(message.message==WM_QUIT){quit=true;result=int(message.wParam);break;}
                    TranslateMessage(&message);DispatchMessageA(&message);
                }
                if(quit)break;
                double inputTime=now();float elapsed=float((inputTime-lastInput)*.001);lastInput=inputTime;
                if(gunMode && mouseGrabbed && !settings.paused && !minimized){updateMaxFlight(GetTickCount(),(par_shortcut(PK_RISE)&PK_ENABLED)!=0);advancePlayer(elapsed);}
                {auto ammo=player.blow?watergun::Ammo::Vacuum:player.throwBall?watergun::Ammo::Ball:selectedAmmo;
                weaponAnimation.advance(elapsed,mouseGrabbed && (player.fire || player.blow || player.throwBall),gunMode && !settings.paused && !minimized,ammo,ammoStrength[size_t(ammo)],player.blow);}
                hitMarker=std::max(0.f,hitMarker-elapsed);weaponKick=std::max(0.f,weaponKick-elapsed*12);
                if(!simulationWorker.busy()){simulationWorker.check();unsigned completed=simulationWorker.completed.load(std::memory_order_acquire);
                    if(completed!=seenCompletion){frameProfile.physicsStep(physics.lastMS,physics.lastStepSeconds);seenCompletion=completed;if(settings.level>=2)stepRate.finished(physics.lastStepMS,renderBusyMS+renderState.captureMS,stepLateMS);else stepRate.reset();}renderState.capture();
                    if(renderState.combat.shots>displayedShots){weaponKick=1;weaponAnimation.fire(watergun::Ammo(renderState.combat.lastShot),renderState.combat.shotStrength,renderState.combat.lastGrenade);}
                    displayedShots=renderState.combat.shots;
                    updateBlowerAnimation();
                    if(renderState.combat.hits!=displayedHits){hitMarker=.16f;displayedHits=renderState.combat.hits;}}
                // The water benchmark ends on simulated time, so a slow run still shoots the same water.
                if(frameProfile.seconds && (waterBenchmark?frameProfile.simulated>=frameProfile.seconds || now()-frameProfile.start>=frameProfile.seconds*4000.0:now()-frameProfile.start>=frameProfile.seconds*1000))break;
                if(minimized || (embeddedParent && (!IsWindowVisible(window) || IsIconic(GetAncestor(window,GA_ROOT))))){if(embeddedParent){releasePointer();settings.paused=true;if(!IsWindow(embeddedParent))break;}Sleep(30);nextStep=nextFrame=now();continue;}
                if(benchmark.running){for(int i=0;i<4 && benchmark.running;++i)benchmark.tick();nextStep=now();}
                else if(!settings.paused && !simulationWorker.busy() && now()>=nextStep){stepLateMS=now()-nextStep;renderState.capture();dispatchSimulation(settings.exact,settings.emitter,currentShot(),physicsStepSeconds());
                    if(!settings.exact){frameProfile.physicsStep(physics.lastMS,physics.lastStepSeconds);renderState.capture();}
                    nextStep=scheduleNextStep(nextStep,now(),1000.0/physicsHertz());
                    if(!settings.exact)nextStep=std::max(nextStep,now());}
                else if(settings.paused)nextStep=now();
                double frame=now();
                if(frame>=nextFrame){frameMS=frameMS*.95+(frame-lastFrame)*.05;lastFrame=frame;double begin=now();render();if(embeddedParent && !hostReady){SetPropA(window,"UnhobbleXPlaygroundReady",(HANDLE)1);hostReady=true;}renderBusyMS=now()-begin;frameProfile.frame(renderBusyMS);nextFrame=renderCap>0?frame+1000.0/renderCap:frame;}
                if(!benchmark.running)frameWaiter.wait(settings.paused || simulationWorker.busy()?nextFrame:std::min(nextStep,nextFrame),simulationWorker.ready);
            }
            simulationWorker.wait();if(simulationWorker.completed.load()!=seenCompletion)frameProfile.physicsStep(physics.lastMS,physics.lastStepSeconds);
            frameProfile.finish();
        }
    } catch(const std::exception& e) {
        if(logFile){fprintf(logFile,"Error: %s\n",e.what());fflush(logFile);}
        if(!headless && !embeddedParent)MessageBoxA(nullptr,e.what(),"Physics Playground",MB_OK|MB_ICONERROR);result=1;
    }
    releasePointer();simulationWorker.stop();
    if(context){integratedOverlay.shutdown();waterRenderer.shutdown();animatedWeapon.shutdown();weaponMesh.shutdown();if(rockArt::buffer)waterRenderer.gl.DeleteBuffers(1,&rockArt::buffer);for(GLuint list:demoFixtureLists)if(list)glDeleteLists(list,1);if(demoFixtureDepth)glDeleteLists(demoFixtureDepth,1);for(GLuint font:fonts)if(font)glDeleteLists(font,256);if(particleTexture)glDeleteTextures(1,&particleTexture);if(shopArt::puffTexture)glDeleteTextures(1,&shopArt::puffTexture);for(GLuint list:shopArt::lists)if(list)glDeleteLists(list,1);if(shopArt::sign)glDeleteLists(shopArt::sign,1);if(rabbitDisplayList)glDeleteLists(rabbitDisplayList,1);
        wglMakeCurrent(nullptr,nullptr);wglDeleteContext(context);}
    if(dc && window)ReleaseDC(window,dc);if(window && IsWindow(window))DestroyWindow(window);
    // Physics globals release after WinMain; keep their output stream alive.
    return result;
}
