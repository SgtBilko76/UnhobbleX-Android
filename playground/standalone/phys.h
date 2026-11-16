#pragma once
// Project-owned physics interface for the standalone game. It holds only what
// the game calls and is written from that usage, not from any vendor header.
#include <cmath>
#include <cstdint>
#include <cfloat>

using PhF32=float;using PhF64=double;using PhU8=uint8_t;using PhU16=uint16_t;using PhU32=uint32_t;

struct PhVec3 {
    float x,y,z;
    PhVec3():x(0),y(0),z(0) {}
    PhVec3(float v):x(v),y(v),z(v) {}
    PhVec3(float a,float b,float c):x(a),y(b),z(c) {}
    float& operator[](int i) { return (&x)[i]; }
    float operator[](int i) const { return (&x)[i]; }
    PhVec3 operator-() const { return {-x,-y,-z}; }
    PhVec3 operator+(const PhVec3& v) const { return {x+v.x,y+v.y,z+v.z}; }
    PhVec3 operator-(const PhVec3& v) const { return {x-v.x,y-v.y,z-v.z}; }
    PhVec3 operator*(float s) const { return {x*s,y*s,z*s}; }
    PhVec3 operator/(float s) const { return {x/s,y/s,z/s}; }
    PhVec3& operator+=(const PhVec3& v) { x+=v.x;y+=v.y;z+=v.z;return *this; }
    PhVec3& operator-=(const PhVec3& v) { x-=v.x;y-=v.y;z-=v.z;return *this; }
    PhVec3& operator*=(float s) { x*=s;y*=s;z*=s;return *this; }
    PhVec3& operator/=(float s) { x/=s;y/=s;z/=s;return *this; }
    bool operator==(const PhVec3& v) const { return x==v.x && y==v.y && z==v.z; }
    bool operator!=(const PhVec3& v) const { return !(*this==v); }
    float dot(const PhVec3& v) const { return x*v.x+y*v.y+z*v.z; }
    PhVec3 cross(const PhVec3& v) const { return {y*v.z-z*v.y,z*v.x-x*v.z,x*v.y-y*v.x}; }
    float magnitudeSquared() const { return dot(*this); }
    float magnitude() const { return std::sqrt(magnitudeSquared()); }
    // Returns the previous length; a zero vector stays zero.
    float normalize() { float m=magnitude();if(m>0)*this/=m;return m; }
    bool isFinite() const { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }
    // Component-wise bounds growth.
    void min(const PhVec3& v) { x=x<v.x?x:v.x;y=y<v.y?y:v.y;z=z<v.z?z:v.z; }
    void max(const PhVec3& v) { x=x>v.x?x:v.x;y=y>v.y?y:v.y;z=z>v.z?z:v.z; }
};
inline PhVec3 operator*(float s,const PhVec3& v) { return v*s; }

// Columns are stored directly so rotation and basis code reads the same way.
struct PhMat33 {
    PhVec3 c[3];
    PhMat33() { id(); }
    void id() { c[0]={1,0,0};c[1]={0,1,0};c[2]={0,0,1}; }
    float& operator()(int row,int column) { return c[column][row]; }
    float operator()(int row,int column) const { return c[column][row]; }
    void rotX(float a) { float s=std::sin(a),k=std::cos(a);c[0]={1,0,0};c[1]={0,k,s};c[2]={0,-s,k}; }
    void rotY(float a) { float s=std::sin(a),k=std::cos(a);c[0]={k,0,-s};c[1]={0,1,0};c[2]={s,0,k}; }
    void rotZ(float a) { float s=std::sin(a),k=std::cos(a);c[0]={k,s,0};c[1]={-s,k,0};c[2]={0,0,1}; }
    void setColumn(int i,const PhVec3& v) { c[i]=v; }
    PhVec3 getColumn(int i) const { return c[i]; }
    PhVec3 operator*(const PhVec3& v) const { return c[0]*v.x+c[1]*v.y+c[2]*v.z; }
    void multiply(const PhVec3& v,PhVec3& out) const { out=*this*v; }
    PhVec3 transposeTimes(const PhVec3& v) const { return {c[0].dot(v),c[1].dot(v),c[2].dot(v)}; }
    void multiplyByTranspose(const PhVec3& v,PhVec3& out) const { out=transposeTimes(v); }
    void setRowMajor(const float* m) { for(int i=0;i<3;++i)c[i]={m[i],m[3+i],m[6+i]}; }
};
struct PhMat34 {
    PhMat33 M;PhVec3 t;
    void id() { M.id();t=PhVec3(); }
    PhVec3 operator*(const PhVec3& v) const { return M*v+t; }
    // World position to this pose's local space.
    PhVec3 operator%(const PhVec3& v) const { return M.transposeTimes(v-t); }
    void multiply(const PhVec3& v,PhVec3& out) const { out=*this*v; }
    void multiplyByTranspose(const PhVec3& v,PhVec3& out) const { out=M.transposeTimes(v-t); }
    // Inverse of a rigid transform.
    void getInverseRT(PhMat34& out) const { for(int i=0;i<3;++i)for(int j=0;j<3;++j)out.M.c[i][j]=M.c[j][i];out.t=-(out.M*t); }
    void getColumnMajor44(float* m) const { for(int i=0;i<3;++i){m[i*4]=M.c[i].x;m[i*4+1]=M.c[i].y;m[i*4+2]=M.c[i].z;m[i*4+3]=0;}m[12]=t.x;m[13]=t.y;m[14]=t.z;m[15]=1; }
    void setColumnMajor44(const float* m) { for(int i=0;i<3;++i)M.c[i]={m[i*4],m[i*4+1],m[i*4+2]};t={m[12],m[13],m[14]}; }
};

// Everything below is backed by phys_jolt.cpp; no backend type appears here, so
// the game does not depend on which rigid-body library sits underneath.
#include <vector>
enum PhForceMode {PH_FORCE,PH_IMPULSE,PH_VELOCITY_CHANGE,PH_ACCELERATION,PH_SMOOTH_IMPULSE,PH_SMOOTH_VELOCITY_CHANGE};
enum PhBodyFlag:PhU32 {PH_BF_DISABLE_GRAVITY=1,PH_BF_KINEMATIC=2};
enum PhActorFlag:PhU32 {PH_AF_DISABLE_COLLISION=1,PH_AF_FLUID_DISABLE_COLLISION=2};
enum PhShapeType {PH_SHAPE_PLANE,PH_SHAPE_SPHERE,PH_SHAPE_BOX,PH_SHAPE_CAPSULE,PH_SHAPE_CONVEX,PH_SHAPE_MESH};
enum PhConvexFlag:PhU32 {PH_CF_COMPUTE_CONVEX=1,PH_CF_16_BIT_INDICES=2};
enum PhParticleFlag:PhU32 {PH_FP_COLLISION_WITH_STATIC=1,PH_FP_COLLISION_WITH_DYNAMIC=2,PH_FP_DELETE=4};
enum PhClothFlag:PhU32 {PH_CLF_GRAVITY=1,PH_CLF_BENDING=2,PH_CLF_DAMPING=4,PH_CLF_COLLISION_TWOWAY=8,PH_CLF_FLUID_COLLISION=16,PH_CLF_HARDWARE=32};
using PhMaterialIndex=PhU16;

enum PhCombineMode {PH_CM_AVERAGE,PH_CM_MIN,PH_CM_MULTIPLY,PH_CM_MAX};
struct PhMaterialDesc {float staticFriction=.5f,dynamicFriction=.5f,restitution=0;PhCombineMode frictionCombineMode=PH_CM_AVERAGE;};
class PhMaterial {
public:
    PhMaterialDesc desc;PhMaterialIndex index=0;
    PhMaterialIndex getMaterialIndex()const{return index;}
    float getDynamicFriction()const{return desc.dynamicFriction;}
    void setDynamicFriction(float v){desc.dynamicFriction=v;}
    void setStaticFriction(float v){desc.staticFriction=v;}
    void setRestitution(float v){desc.restitution=v;}
};
struct PhTriangleMeshDesc {PhU32 numVertices=0,numTriangles=0,pointStrideBytes=0,triangleStrideBytes=0,flags=0;const void* points=nullptr;const void* triangles=nullptr;};
using PhConvexMeshDesc=PhTriangleMeshDesc;
using PhClothMeshDesc=PhTriangleMeshDesc;
// Meshes own a plain copy of their geometry. Convex meshes keep their hull so
// the game can rebuild render surfaces from what collision actually uses.
class PhTriangleMesh {public:std::vector<PhVec3> points;std::vector<PhU32> indices;};
class PhClothMesh {public:std::vector<PhVec3> points;std::vector<PhU32> indices;};
class PhConvexMesh {public:std::vector<PhVec3> points;std::vector<PhU32> indices;bool saveToDesc(PhConvexMeshDesc& d)const;};

struct PhShapeDesc {PhMaterialIndex materialIndex=0;PhMat34 localPose;PhShapeType type;explicit PhShapeDesc(PhShapeType t):type(t){}};
struct PhBoxShapeDesc:PhShapeDesc {PhVec3 dimensions;PhBoxShapeDesc():PhShapeDesc(PH_SHAPE_BOX){}};
struct PhSphereShapeDesc:PhShapeDesc {float radius=1;PhSphereShapeDesc():PhShapeDesc(PH_SHAPE_SPHERE){}};
struct PhCapsuleShapeDesc:PhShapeDesc {float radius=1,height=1;PhCapsuleShapeDesc():PhShapeDesc(PH_SHAPE_CAPSULE){}};
struct PhPlaneShapeDesc:PhShapeDesc {PhPlaneShapeDesc():PhShapeDesc(PH_SHAPE_PLANE){}};
struct PhConvexShapeDesc:PhShapeDesc {PhConvexMesh* meshData=nullptr;PhConvexShapeDesc():PhShapeDesc(PH_SHAPE_CONVEX){}};
struct PhTriangleMeshShapeDesc:PhShapeDesc {PhTriangleMesh* meshData=nullptr;PhTriangleMeshShapeDesc():PhShapeDesc(PH_SHAPE_MESH){}};
struct PhBodyDesc {PhU32 flags=0;float mass=0,linearDamping=0,angularDamping=.05f,maxAngularVelocity=-1,sleepLinearVelocity=-1,sleepAngularVelocity=-1;PhVec3 linearVelocity,angularVelocity;};
template<class T> struct PhList:std::vector<T> {void pushBack(const T& v){this->push_back(v);}};
struct PhActorDesc {PhMat34 globalPose;PhList<PhShapeDesc*> shapes;PhBodyDesc* body=nullptr;float density=0;PhU32 flags=0;};

class PhShape {public:PhShapeType type;PhMaterialIndex material=0;PhShapeType getType()const{return type;}PhMaterialIndex getMaterial()const{return material;}};
class PhScene;class PhPhysicsSDK;
class PhActor {
    friend class PhScene;friend class PhPhysicsSDK;PhScene* scene=nullptr;PhU32 body=0,bodyFlags=0,actorFlags=0;float mass=0;std::vector<PhShape> shapeData;std::vector<PhShape*> shapePointers;
public:
    PhVec3 getGlobalPosition()const;PhMat33 getGlobalOrientation()const;PhMat34 getGlobalPose()const;void setGlobalPosition(const PhVec3& p);void moveGlobalPosition(const PhVec3& p);
    PhVec3 getLinearVelocity()const;void setLinearVelocity(const PhVec3& v);PhVec3 getAngularVelocity()const;void setAngularVelocity(const PhVec3& v);
    void setLinearDamping(float v);void setAngularDamping(float v);void addForce(const PhVec3& f,PhForceMode mode=PH_FORCE,bool wake=true);void addForceAtPos(const PhVec3& f,const PhVec3& p,PhForceMode mode=PH_FORCE,bool wake=true);
    bool isSleeping()const;void wakeUp(float seconds=.4f);void putToSleep();float getMass()const{return mass;}
    bool readBodyFlag(PhU32 f)const{return (bodyFlags&f)!=0;}void raiseBodyFlag(PhU32 f);void clearBodyFlag(PhU32 f);
    bool readActorFlag(PhU32 f)const{return (actorFlags&f)!=0;}void raiseActorFlag(PhU32 f);void clearActorFlag(PhU32 f);
    PhU32 getNbShapes()const{return PhU32(shapeData.size());}PhShape*const* getShapes()const{return shapePointers.data();}
};
struct PhParticleData {PhU32* numParticlesPtr=nullptr;float* bufferPos=nullptr;float* bufferVel=nullptr;float* bufferLife=nullptr;float* bufferDensity=nullptr;PhU32* bufferId=nullptr;PhU32* bufferFlag=nullptr;
    PhU32 bufferPosByteStride=0,bufferVelByteStride=0,bufferLifeByteStride=0,bufferDensityByteStride=0,bufferIdByteStride=0,bufferFlagByteStride=0;};
struct PhParticleIdData {PhU32* numIdsPtr=nullptr;PhU32* bufferId=nullptr;PhU32 bufferIdByteStride=0;};
struct PhParticleUpdateData {PhU32 numUpdates=0;const PhU32* bufferId=nullptr;const PhU32* bufferFlag=nullptr;const float* bufferForce=nullptr;PhU32 bufferIdByteStride=0,bufferFlagByteStride=0,bufferForceByteStride=0;PhForceMode forceMode=PH_FORCE;};
struct PhFluidDesc {PhU32 maxParticles=0;PhParticleData particlesWriteData,initialParticleData;PhParticleIdData particleCreationIdWriteData;};
class PhFluid {
public:
    struct Impl;Impl* impl=nullptr;
    PhU32 addParticles(const PhParticleData& data);void updateParticles(const PhParticleUpdateData& data);
};
struct PhMeshData {void* verticesPosBegin=nullptr;void* verticesNormalBegin=nullptr;void* indicesBegin=nullptr;PhU32 verticesPosByteStride=0,verticesNormalByteStride=0,indicesByteStride=0,maxVertices=0,maxIndices=0;PhU32* numVerticesPtr=nullptr;PhU32* numIndicesPtr=nullptr;PhU32* dirtyBufferFlagsPtr=nullptr;};
struct PhClothDesc {PhClothMesh* clothMesh=nullptr;PhMat34 globalPose;PhU32 flags=0,solverIterations=5;float toFluidResponseCoefficient=0,fromFluidResponseCoefficient=0,thickness=.01f,density=1,bendingStiffness=1,stretchingStiffness=1,dampingCoefficient=.5f,friction=.5f;PhMeshData meshData;};
class PhCloth {
public:
    struct Impl;Impl* impl=nullptr;
    bool isSleeping()const;void putToSleep();PhU32 getFlags()const{return 0;}void setWindAcceleration(const PhVec3& v);void addForceAtVertex(const PhVec3& f,PhU32 vertex,PhForceMode mode=PH_FORCE);void attachVertexToGlobalPosition(PhU32 vertex,const PhVec3& p);
};
struct PhSceneDesc {PhVec3 gravity;};
class PhScene {
public:
    struct Impl;Impl* impl=nullptr;
    PhActor* createActor(const PhActorDesc& d);void releaseActor(PhActor& a);PhMaterial* createMaterial(const PhMaterialDesc& d);PhMaterial* getMaterialFromIndex(PhMaterialIndex i);PhU32 getNbActors()const;
    bool raycast(const PhVec3& origin,const PhVec3& direction,float length,PhVec3& hit,PhVec3& normal,const PhActor* ignore=nullptr)const;PhFluid* createFluid(const PhFluidDesc& d);PhCloth* createCloth(const PhClothDesc& d);void setThreads(unsigned threads);void setStepSeconds(float seconds);void step(float dt);
    // Last step's milliseconds: cloth, rigid bodies, then the water's neighbour search, density passes, collision rays, body impulses and smoothing, then water on cloth.
    void stepTimings(double out[8])const;
};
class PhPhysicsSDK {
public:
    PhScene* createScene(const PhSceneDesc& d);void releaseScene(PhScene& s);
    PhTriangleMesh* createTriangleMesh(const PhTriangleMeshDesc& d);void releaseTriangleMesh(PhTriangleMesh& m){delete &m;}
    PhConvexMesh* createConvexMesh(const PhConvexMeshDesc& d);void releaseConvexMesh(PhConvexMesh& m){delete &m;}
    PhClothMesh* createClothMesh(const PhClothMeshDesc& d);void releaseClothMesh(PhClothMesh& m){delete &m;}
};
