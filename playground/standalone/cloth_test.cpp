// Cloth behaviour through the public physics interface: the checks a curtain
// with no collision or bending cannot pass.
#include "phys.h"
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <chrono>
static void check(bool ok,const char* name){if(!ok){printf("FAILED: %s\n",name);exit(1);}}
struct Sheet {
    std::vector<PhVec3> points,normals;std::vector<PhU32> indices,output;PhU32 count=0,indexCount=0;PhCloth* cloth=nullptr;unsigned side=0;
    // A square grid in the plane given by its two edge directions.
    void build(PhPhysicsSDK& sdk,PhScene& scene,unsigned n,float spacing,PhVec3 origin,PhVec3 across,PhVec3 down,float bending=.35f){
        side=n;for(unsigned y=0;y<n;++y)for(unsigned x=0;x<n;++x)points.push_back(origin+across*(x*spacing)+down*(y*spacing));
        for(unsigned y=0;y+1<n;++y)for(unsigned x=0;x+1<n;++x){PhU32 a=y*n+x,b=a+1,c=a+n,d=c+1;for(PhU32 v:{a,c,b,b,c,d})indices.push_back(v);}
        PhClothMeshDesc mesh;mesh.numVertices=PhU32(points.size());mesh.numTriangles=PhU32(indices.size()/3);mesh.points=points.data();mesh.triangles=indices.data();mesh.pointStrideBytes=sizeof(PhVec3);mesh.triangleStrideBytes=12;
        auto* made=sdk.createClothMesh(mesh);normals.resize(points.size());output.resize(indices.size());count=PhU32(points.size());indexCount=PhU32(indices.size());
        PhClothDesc d;d.clothMesh=made;d.flags=PH_CLF_GRAVITY|PH_CLF_BENDING|PH_CLF_DAMPING|PH_CLF_COLLISION_TWOWAY|PH_CLF_FLUID_COLLISION;d.thickness=.035f;d.density=.175f;d.bendingStiffness=bending;d.stretchingStiffness=.95f;d.dampingCoefficient=.18f;d.solverIterations=8;d.toFluidResponseCoefficient=.5f;d.fromFluidResponseCoefficient=.25f;
        d.meshData.verticesPosBegin=points.data();d.meshData.verticesNormalBegin=normals.data();d.meshData.verticesPosByteStride=d.meshData.verticesNormalByteStride=sizeof(PhVec3);d.meshData.maxVertices=count;d.meshData.numVerticesPtr=&count;d.meshData.indicesBegin=output.data();d.meshData.indicesByteStride=4;d.meshData.maxIndices=indexCount;d.meshData.numIndicesPtr=&indexCount;
        cloth=scene.createCloth(d);
    }
    void pinTop(){for(unsigned x=0;x<side;++x)cloth->attachVertexToGlobalPosition(x,points[x]);}
    void nudge(){cloth->addForceAtVertex(PhVec3(0,0,.5f),side*side/2,PH_VELOCITY_CHANGE);}
    float longestStretch(float spacing)const{float worst=0;for(unsigned y=0;y<side;++y)for(unsigned x=0;x+1<side;++x)worst=std::max(worst,(points[y*side+x+1]-points[y*side+x]).magnitude()/spacing);return worst;}
    bool finite()const{for(const auto& p:points)if(!p.isFinite())return false;return true;}
};
struct World {PhPhysicsSDK sdk;PhScene* scene;World(){PhSceneDesc d;d.gravity=PhVec3(0,-17.31f,0);scene=sdk.createScene(d);scene->setThreads(2);}~World(){sdk.releaseScene(*scene);}void steps(int n){for(int i=0;i<n;++i)scene->step(1.f/60);}};
static PhActor* solid(PhScene& s,PhVec3 at,PhVec3 half){PhBoxShapeDesc box;box.dimensions=half;PhActorDesc a;a.globalPose.t=at;a.shapes.pushBack(&box);return s.createActor(a);}
static PhActor* ball(PhScene& s,PhVec3 at,PhVec3 velocity,float radius=.25f,float mass=.5f){PhSphereShapeDesc sphere;sphere.radius=radius;PhBodyDesc body;body.mass=mass;body.linearVelocity=velocity;PhActorDesc a;a.globalPose.t=at;a.shapes.pushBack(&sphere);a.body=&body;return s.createActor(a);}
int main(){
    {   // Hanging: pins hold, cloth does not over-stretch, and it comes to rest.
        World w;Sheet s;s.build(w.sdk,*w.scene,23,.2f,PhVec3(-2.2f,6,0),PhVec3(1,0,0),PhVec3(0,-1,0));s.pinTop();PhVec3 pin=s.points[3];
        check(s.cloth->isSleeping(),"new cloth starts asleep");w.steps(30);check(s.cloth->isSleeping(),"idle cloth stayed parked");
        s.nudge();check(!s.cloth->isSleeping(),"a force wakes cloth");float worst=0;
        for(int i=0;i<600 && !s.cloth->isSleeping();++i){w.steps(1);worst=std::max(worst,s.longestStretch(.2f));}
        check(s.finite() && (s.points[3]-pin).magnitude()<1e-5f,"pins held");check(worst<1.25f,"stretch stayed bounded");
        printf("Hanging sheet: worst stretch %.3f, asleep %d.\n",worst,int(s.cloth->isSleeping()));check(s.cloth->isSleeping(),"settled cloth sleeps");
    }
    {   // Bending stiffness changes the shape: a stiffer flap droops less.
        float tip[2];for(int k=0;k<2;++k){World w;Sheet s;s.build(w.sdk,*w.scene,15,.2f,PhVec3(0,6,0),PhVec3(1,0,0),PhVec3(0,0,1),k?.9f:.02f);s.pinTop();s.nudge();w.steps(240);tip[k]=s.points[14*15+7].y;}
        printf("Bending: tip height soft %.3f, stiff %.3f.\n",tip[0],tip[1]);check(tip[1]>tip[0]+.05f,"bending stiffness resists folding");
    }
    {   // Scenery: a sheet dropped on a static block drapes instead of passing through.
        World w;solid(*w.scene,PhVec3(0,1,0),PhVec3(1,1,1));solid(*w.scene,PhVec3(0,-1,0),PhVec3(20,1,20));Sheet s;s.build(w.sdk,*w.scene,17,.2f,PhVec3(-1.6f,3,-1.6f),PhVec3(1,0,0),PhVec3(0,0,1));s.nudge();w.steps(240);
        float low=1e9f;unsigned onTop=0;for(const auto& p:s.points){low=std::min(low,p.y);if(fabsf(p.x)<.8f && fabsf(p.z)<.8f){check(p.y>1.9f,"cloth passed through a static block");++onTop;}}
        printf("Drape: %u vertices held on the block, lowest %.3f.\n",onTop,low);check(onTop>10 && low>-.1f,"cloth stopped on block and floor");check(s.finite(),"drape stayed finite");
    }
    {   // A thrown ball hits between vertices: it must not pass untouched, and both sides react.
        World w;Sheet s;s.build(w.sdk,*w.scene,23,.2f,PhVec3(-2.2f,6,0),PhVec3(1,0,0),PhVec3(0,-1,0));s.pinTop();PhActor* b=ball(*w.scene,PhVec3(.1f,3.9f,-1.5f),PhVec3(0,8.65f,8));
        std::vector<PhVec3> start=s.points;w.steps(45);float moved=0;for(size_t i=0;i<start.size();++i)moved=std::max(moved,(s.points[i]-start[i]).magnitude());float speed=b->getLinearVelocity().z;
        printf("Ball: cloth moved %.3f, ball z speed %.3f of 8.\n",moved,speed);check(!s.cloth->isSleeping() && moved>.25f,"ball wakes and pushes cloth");check(speed<7.8f,"cloth pushes back on a ball");check(s.finite(),"ball hit stayed finite");
    }
    {   // A walking player capsule pushes the curtain aside and is not blocked by it.
        World w;Sheet s;s.build(w.sdk,*w.scene,23,.2f,PhVec3(-2.2f,6,0),PhVec3(1,0,0),PhVec3(0,-1,0));s.pinTop();PhCapsuleShapeDesc capsule;capsule.radius=.38f;capsule.height=2.1f;PhBodyDesc body;body.flags=PH_BF_KINEMATIC;PhActorDesc a;a.body=&body;a.density=80;a.globalPose.t=PhVec3(0,3,-1.5f);a.shapes.pushBack(&capsule);PhActor* player=w.scene->createActor(a);
        for(int i=0;i<60;++i){player->moveGlobalPosition(PhVec3(0,3,-1.5f+i*.05f));w.steps(1);}float push=0;for(const auto& p:s.points)push=std::max(push,p.z);
        printf("Player: curtain pushed %.3f forward.\n",push);check(push>.8f,"player capsule pushes the curtain");
    }
    {   // A water jet stops at the sheet, shoves it, and most water stays on its own side.
        World w;Sheet s;s.build(w.sdk,*w.scene,23,.2f,PhVec3(-2.2f,6,0),PhVec3(1,0,0),PhVec3(0,-1,0));s.pinTop();std::vector<PhVec3> outPos(65535),outVel(65535);std::vector<PhU32> ids(65535),created(65535);PhU32 live=0,createdCount=0;
        PhFluidDesc d;d.maxParticles=65535;d.particlesWriteData.numParticlesPtr=&live;d.particlesWriteData.bufferPos=&outPos[0].x;d.particlesWriteData.bufferPosByteStride=sizeof(PhVec3);d.particlesWriteData.bufferVel=&outVel[0].x;d.particlesWriteData.bufferVelByteStride=sizeof(PhVec3);d.particlesWriteData.bufferId=ids.data();d.particlesWriteData.bufferIdByteStride=4;d.particleCreationIdWriteData.numIdsPtr=&createdCount;d.particleCreationIdWriteData.bufferId=created.data();d.particleCreationIdWriteData.bufferIdByteStride=4;
        PhFluid* water=w.scene->createFluid(d);std::vector<PhVec3> start=s.points;
        for(int step=0;step<40;++step){std::vector<PhVec3> p,v;for(int y=0;y<5;++y)for(int x=0;x<5;++x){p.push_back(PhVec3(-.3f+x*.14f,3.6f+y*.14f,-1.2f));v.push_back(PhVec3(0,2.f,14));}PhU32 n=PhU32(p.size());PhParticleData in;in.numParticlesPtr=&n;in.bufferPos=&p[0].x;in.bufferPosByteStride=sizeof(PhVec3);in.bufferVel=&v[0].x;in.bufferVelByteStride=sizeof(PhVec3);water->addParticles(in);w.steps(1);}
        w.steps(10);float front=-1e9f;for(const auto& p:s.points)front=std::max(front,p.z);unsigned through=0;for(PhU32 i=0;i<live;++i){if(outPos[i].z>front+.15f)++through;check(outPos[i].isFinite(),"water stayed finite");}float moved=0;for(size_t i=0;i<start.size();++i)moved=std::max(moved,(s.points[i]-start[i]).magnitude());
        printf("Water: %u of %u past the sheet, cloth moved %.3f.\n",through,live,moved);check(live>500 && through*5<live,"cloth blocks most of a jet");check(moved>.1f && !s.cloth->isSleeping(),"water pushes and wakes cloth");
    }
    {   // Observational cost: the game has three 529-vertex curtains, all awake here.
        World w;Sheet s[3];for(int i=0;i<3;++i){s[i].build(w.sdk,*w.scene,23,.2f,PhVec3(-2.2f,6,i*3.f),PhVec3(1,0,0),PhVec3(0,-1,0));s[i].pinTop();}
        ball(*w.scene,PhVec3(0,3,-1.f),PhVec3(0,9,6));for(int i=0;i<3;++i)s[i].nudge();auto start=std::chrono::steady_clock::now();w.steps(120);
        printf("Three awake curtains: %.3f ms per step, whole scene.\n",std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/120);
    }
    puts("Cloth test passed.");return 0;
}
