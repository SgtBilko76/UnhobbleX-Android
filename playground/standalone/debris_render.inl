// All rocks share one vertex buffer. A rock's triangles keep a fixed slot and are
// rewritten only when it changes, so settled debris needs no per-frame CPU work.
namespace rockArt {
struct Vertex {float position[3],normal[3];unsigned char tint[4];};
constexpr unsigned perRock=60;
struct Mesh {PhVec3 corner[perRock],facet[perRock];};
inline float lump(int seed){float v=sinf(float(seed)*12.9898f)*43758.5453f;return v-floorf(v);}
// Three dented, slightly flattened icosahedra.
inline const Mesh* meshes(){
    static Mesh list[3];static bool built=false;if(built)return list;built=true;
    const float t=1.618034f;const PhVec3 raw[12]={{-1,t,0},{1,t,0},{-1,-t,0},{1,-t,0},{0,-1,t},{0,1,t},{0,-1,-t},{0,1,-t},{t,0,-1},{t,0,1},{-t,0,-1},{-t,0,1}};
    static const int faces[20][3]={{0,11,5},{0,5,1},{0,1,7},{0,7,10},{0,10,11},{1,5,9},{5,11,4},{11,10,2},{10,7,6},{7,1,8},{3,9,4},{3,4,2},{3,2,6},{3,6,8},{3,8,9},{4,9,5},{2,4,11},{6,2,10},{8,6,7},{9,8,1}};
    const PhVec3 stretch[3]={{1.15f,.72f,.95f},{.9f,.84f,1.2f},{1.05f,.95f,.85f}};
    for(int s=0;s<3;++s){PhVec3 v[12];for(int i=0;i<12;++i){PhVec3 d=raw[i];d.normalize();float dent=.72f+.40f*lump(i*7+s*31+1);v[i]=PhVec3(d.x*stretch[s].x*dent,d.y*stretch[s].y*dent,d.z*stretch[s].z*dent);}
        for(int f=0;f<20;++f){PhVec3 a=v[faces[f][0]],b=v[faces[f][1]],c=v[faces[f][2]],n=(b-a).cross(c-a);n.normalize();const PhVec3 tri[3]={a,b,c};for(int k=0;k<3;++k){list[s].corner[f*3+k]=tri[k];list[s].facet[f*3+k]=n;}}}
    return list;
}
std::vector<Vertex> vertices;std::vector<unsigned> seen;GLuint buffer=0;size_t bufferBytes=0;unsigned drawn=0;
inline void writeRock(const DebrisRock& r,unsigned slot,float fade){
    Vertex* out=vertices.data()+size_t(slot)*perRock;
    if(r.life<=0 || r.radius<=0){memset(out,0,sizeof(Vertex)*perRock);return;}
    float seed=float(slot)*.61803f;seed-=floorf(seed);
    PhVec3 axis(sinf(seed*6.2831853f),.45f+seed,cosf(seed*17.f));axis.normalize();float c=cosf(r.angle),s=sinf(r.angle),u=1-c;
    const float m[9]={c+axis.x*axis.x*u,axis.x*axis.y*u-axis.z*s,axis.x*axis.z*u+axis.y*s,axis.y*axis.x*u+axis.z*s,c+axis.y*axis.y*u,axis.y*axis.z*u-axis.x*s,axis.z*axis.x*u-axis.y*s,axis.z*axis.y*u+axis.x*s,c+axis.z*axis.z*u};
    // A resting rock sinks into the ground as it shrinks away.
    const float left=std::min(1.f,r.life/fade),size=r.radius*(.25f+.75f*left),sink=r.resting?r.radius*1.7f*(1-left):0;const Mesh& mesh=meshes()[r.shape%3];
    const float shade=.82f+.3f*seed;const unsigned char tint[4]={(unsigned char)(150*shade),(unsigned char)(136*shade),(unsigned char)(118*shade),255};
    for(unsigned i=0;i<perRock;++i){const PhVec3& p=mesh.corner[i];const PhVec3& n=mesh.facet[i];auto& v=out[i];
        v.position[0]=r.position.x+size*(m[0]*p.x+m[1]*p.y+m[2]*p.z);v.position[1]=r.position.y-sink+size*(m[3]*p.x+m[4]*p.y+m[5]*p.z);v.position[2]=r.position.z+size*(m[6]*p.x+m[7]*p.y+m[8]*p.z);
        v.normal[0]=m[0]*n.x+m[1]*n.y+m[2]*n.z;v.normal[1]=m[3]*n.x+m[4]*n.y+m[5]*n.z;v.normal[2]=m[6]*n.x+m[7]*n.y+m[8]*n.z;memcpy(v.tint,tint,4);}
}
}
void refreshRocks(){
    using namespace rockArt;const auto& rocks=renderState.rocks;const unsigned n=unsigned(rocks.size());
    if(seen.size()!=n){vertices.resize(size_t(n)*perRock);seen.assign(n,~0u);}
    unsigned low=n,high=0;for(unsigned i=0;i<n;++i)if(seen[i]!=rocks[i].stamp){seen[i]=rocks[i].stamp;writeRock(rocks[i],i,Physics::rockFade);low=std::min(low,i);high=i+1;}
    drawn=n*perRock;if(!waterRenderer.available || low>=high)return;
    auto& gl=waterRenderer.gl;if(!buffer)gl.GenBuffers(1,&buffer);gl.BindBuffer(0x8892,buffer);const size_t bytes=vertices.size()*sizeof(Vertex);
    if(bytes>bufferBytes){bufferBytes=bytes;gl.BufferData(0x8892,std::ptrdiff_t(bytes),vertices.data(),0x88E8);}
    else gl.BufferSubData(0x8892,std::ptrdiff_t(size_t(low)*perRock*sizeof(Vertex)),std::ptrdiff_t(size_t(high-low)*perRock*sizeof(Vertex)),vertices.data()+size_t(low)*perRock);
    gl.BindBuffer(0x8892,0);
}
void drawRocks(){
    using namespace rockArt;if(!drawn)return;auto& gl=waterRenderer.gl;const bool vbo=waterRenderer.available && buffer;
    const char* base=nullptr;if(vbo)gl.BindBuffer(0x8892,buffer);else base=(const char*)vertices.data();
    glDisable(GL_TEXTURE_2D);glTexCoord3f(0,0,0);glEnableClientState(GL_VERTEX_ARRAY);glEnableClientState(GL_NORMAL_ARRAY);glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3,GL_FLOAT,sizeof(Vertex),base+offsetof(Vertex,position));glNormalPointer(GL_FLOAT,sizeof(Vertex),base+offsetof(Vertex,normal));glColorPointer(4,GL_UNSIGNED_BYTE,sizeof(Vertex),base+offsetof(Vertex,tint));
    glDrawArrays(GL_TRIANGLES,0,GLsizei(drawn));
    glDisableClientState(GL_COLOR_ARRAY);glDisableClientState(GL_NORMAL_ARRAY);glDisableClientState(GL_VERTEX_ARRAY);if(vbo)gl.BindBuffer(0x8892,0);glColor4f(1,1,1,1);
}
