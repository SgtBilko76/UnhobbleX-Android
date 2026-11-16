#pragma once
// Position-based cloth core: stretch and bending distance constraints over a
// triangle mesh, with per-vertex mass from triangle area. Collision lives in
// the backend, which only moves vertices between solves.
#include "phys.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <utility>
#include <vector>
struct ClothSolver {
    struct Link {PhU32 a,b;float rest;};
    std::vector<PhVec3> positions,previous,normals;std::vector<float> mass,inverseMass;std::vector<Link> stretch,bend;std::vector<PhU32> indices;
    void build(const std::vector<PhVec3>& start,const std::vector<PhU32>& triangles,float density){
        positions=previous=start;normals.assign(start.size(),PhVec3(0,0,1));indices=triangles;mass.assign(start.size(),0.f);
        // Each interior edge joins two triangles; their far corners form a bend link.
        std::map<std::pair<PhU32,PhU32>,PhU32> opposite;
        auto link=[&](std::vector<Link>& list,PhU32 a,PhU32 b){list.push_back({a,b,(positions[a]-positions[b]).magnitude()});};
        for(size_t t=0;t+2<indices.size();t+=3){const PhU32 v[3]={indices[t],indices[t+1],indices[t+2]};
            float area=(positions[v[1]]-positions[v[0]]).cross(positions[v[2]]-positions[v[0]]).magnitude()*.5f;for(PhU32 i:v)mass[i]+=density*area/3;
            for(int k=0;k<3;++k){PhU32 a=v[k],b=v[(k+1)%3],far=v[(k+2)%3];if(a>b)std::swap(a,b);auto found=opposite.find({a,b});
                if(found==opposite.end()){opposite[{a,b}]=far;link(stretch,a,b);}else if(found->second!=far)link(bend,found->second,far);}}
        inverseMass.resize(mass.size());for(size_t i=0;i<mass.size();++i)inverseMass[i]=1.f/std::max(1e-4f,mass[i]);
        updateNormals();
    }
    void pin(PhU32 vertex,const PhVec3& p){positions[vertex]=previous[vertex]=p;inverseMass[vertex]=0;}
    void integrate(float dt,const PhVec3& acceleration,float damping){float keep=std::max(0.f,1.f-damping*dt);
        for(size_t i=0;i<positions.size();++i){if(inverseMass[i]==0)continue;PhVec3 moved=(positions[i]-previous[i])*keep;previous[i]=positions[i];positions[i]+=moved+acceleration*(dt*dt);}}
    void solve(unsigned iterations,float stretchStiffness,float bendStiffness){iterations=std::max(1u,iterations);
        auto perIteration=[&](float s){return 1.f-std::pow(1.f-std::clamp(s,0.f,.999f),1.f/float(iterations));};
        const float stretchK=perIteration(stretchStiffness),bendK=perIteration(bendStiffness);
        auto apply=[&](const Link& l,float k){PhVec3 d=positions[l.b]-positions[l.a];float length=d.magnitude(),total=inverseMass[l.a]+inverseMass[l.b];if(length<1e-6f || total==0)return;
            d*=k*(length-l.rest)/(length*total);positions[l.a]+=d*inverseMass[l.a];positions[l.b]-=d*inverseMass[l.b];};
        for(unsigned it=0;it<iterations;++it){for(const auto& l:stretch)apply(l,stretchK);for(const auto& l:bend)apply(l,bendK);}
    }
    void updateNormals(){std::fill(normals.begin(),normals.end(),PhVec3());
        for(size_t t=0;t+2<indices.size();t+=3){PhVec3 f=(positions[indices[t+1]]-positions[indices[t]]).cross(positions[indices[t+2]]-positions[indices[t]]);for(int k=0;k<3;++k)normals[indices[t+k]]+=f;}
        for(auto& n:normals){if(n.magnitudeSquared()>1e-12f)n.normalize();else n=PhVec3(0,0,1);}}
    float largestMoveSquared()const{float largest=0;for(size_t i=0;i<positions.size();++i)largest=std::max(largest,(positions[i]-previous[i]).magnitudeSquared());return largest;}
};
