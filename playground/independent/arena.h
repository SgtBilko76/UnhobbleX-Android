#pragma once
#include <Jolt/Jolt.h>
#include <Jolt/Math/Vec3.h>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <cstdint>
#include <cstring>

// The committed UXB file is a neutral asset, not a PhysX binary or SDK type.
struct ArenaTriangle { uint32_t i[3], material; float normals[9], uv[6]; };
struct ArenaMaterial {
    std::string name; float color[3]{}, emission=0, specular=0, scale[2]{1,1}; uint32_t texture=0;
};
struct ArenaObject {
    std::string name; uint32_t kind=0, group=0; float matrix[9]{}, pos[3]{}, half[3]{};
    std::vector<JPH::Float3> vertices; std::vector<ArenaTriangle> triangles;
    JPH::Vec3 transform(const JPH::Float3& v) const {
        return JPH::Vec3(pos[0]+matrix[0]*v.x+matrix[1]*v.y+matrix[2]*v.z,
                         pos[1]+matrix[3]*v.x+matrix[4]*v.y+matrix[5]*v.z,
                         pos[2]+matrix[6]*v.x+matrix[7]*v.y+matrix[8]*v.z);
    }
};
struct Arena {
    std::vector<ArenaMaterial> materials; std::vector<ArenaObject> objects; std::vector<std::string> textureFiles;
    std::string folder;
    void load(const char* path) {
        std::ifstream f(path,std::ios::binary); if(!f)throw std::runtime_error("Cannot open arena. Run from the repository root.");
        auto read=[&](void* p,size_t n){if(n>16000000 || !f.read(static_cast<char*>(p),std::streamsize(n)))throw std::runtime_error("Invalid arena asset");};
        auto u=[&](){uint32_t n;read(&n,4);return n;};
        auto string=[&](){uint32_t n=u();if(n>1024)throw std::runtime_error("Invalid arena string");std::string s(n,'\0');if(n)read(s.data(),n);return s;};
        char magic[8];read(magic,8);if(memcmp(magic,"UXBGE02\0",8))throw std::runtime_error("Unsupported arena format");
        auto nm=u(),no=u(),nt=u();if(nm>128 || no>2048 || nt>32)throw std::runtime_error("Invalid arena counts");
        std::string assetPath(path);auto slash=assetPath.find_last_of("/\\");folder=slash==std::string::npos?"":assetPath.substr(0,slash+1);
        textureFiles.clear();for(uint32_t i=0;i<nt;++i)textureFiles.push_back(string());
        materials.resize(nm);for(auto& m:materials){m.name=string();read(m.color,12);read(&m.emission,4);read(&m.specular,4);m.texture=u();read(m.scale,8);
            if(m.texture>nt)throw std::runtime_error("Invalid arena texture index");}
        objects.resize(no);for(auto& o:objects){o.name=string();o.kind=u();o.group=u();float props[3];read(props,12);read(o.matrix,36);read(o.pos,12);read(o.half,12);
            auto nv=u();if(nv>100000)throw std::runtime_error("Invalid vertices");o.vertices.resize(nv);read(o.vertices.data(),nv*sizeof(JPH::Float3));
            auto n=u();if(n>200000)throw std::runtime_error("Invalid triangles");o.triangles.resize(n);read(o.triangles.data(),n*sizeof(ArenaTriangle));
            for(const auto& t:o.triangles){if(t.material>=nm || t.i[0]>=nv || t.i[1]>=nv || t.i[2]>=nv)throw std::runtime_error("Invalid triangle");}
            auto pins=u();if(pins>100)throw std::runtime_error("Invalid pins");std::vector<uint32_t> ignored(pins);if(pins)read(ignored.data(),pins*4);
        }
    }
};
static_assert(sizeof(ArenaTriangle)==76,"UXB triangle layout changed");
