// Bounded, cosmetic neighbor forces for the native NPI goo pool. No SDK calls.
#pragma once
#include "settled_liquid.h"
#include <algorithm>
#include <chrono>
#include <unordered_map>
#include <utility>

namespace bl2_goo {
using settled_liquid::Vec3;
struct Point { uint32_t id; Vec3 position,velocity,normal; float pull_scale=1; };
inline float attraction_scale(float age) {
    if(!std::isfinite(age)) return .1f;
    float t=std::max(0.f,std::min(1.f,age/6));
    return 5*(1-t)+.1f*t;
}
struct Delta { uint32_t id; Vec3 velocity; };
struct Config {
    float hz=15, radius=.48f, cohesion=5, separation=20, viscosity=2, max_delta=.2f;
    float group_reach=2; // coarse groups bridge gaps beyond the detailed kernel
    float rest_fraction=.6f, density_fraction=1.f/1.5f;
    float spacing_scale=1; // enlarge separation AND its search kernel together
    float contact_fraction=.4f/1.5f; // floor-height guard is independent of droplet spacing
    float group_cohesion=2,group_viscosity=1;
    float gathering=1; // cheap, broad contact-only gathering, independent of pair sampling
    float pressure=0; // sampled density-pressure approximation; 0 preserves standard Mode 3
    unsigned particles=4096, checks=65536, neighbors=12, budget_us=1500;
    // Separation: every pass, every pair of goo closer than this is pushed apart (0 = off). The authored SPH rest spacing
    // (1/restParticlesPerMeter): no-interaction goo otherwise stacks into the same low points (W1 goo packing 8-30x rest).
    float spacing=0, separation_speed=1.5f;
};
// q=1 is standard cohesive Mode 3. Only Adaptive can promote above it.
// Keep rest spacing, radius and correction caps across detail transitions.
inline void quality(Config& c,float q) {
    q=std::isfinite(q)?std::max(0.f,std::min(2.f,q)):1.f;
    float base=std::min(1.f,q),rich=std::max(0.f,q-1);
    c.hz=5+10*base+45*rich;
    c.particles=256+unsigned(3840*base)+unsigned(12288*rich);
    c.checks=4096+unsigned(61440*base)+unsigned(196608*rich);
    c.neighbors=4+unsigned(8*base)+unsigned(20*rich);
    c.budget_us=250+unsigned(1250*base)+unsigned(2500*rich);
    c.cohesion=5+2*rich; c.viscosity=2+rich; c.pressure=8*rich;
    c.group_cohesion=2+rich; c.group_viscosity=1+.5f*rich;
}
// Live overrides from the goo tuner (local\GooTuner.bat). NaN leaves a value to quality() and the defaults. Applied after
// quality() on every sync, so an override also holds under adaptive quality. Out-of-range values are clamped.
struct Tuning {
    float separation_distance=NAN;   // multiple of the authored rest spacing (1/restParticlesPerMeter); 0 turns separation off
    float separation_speed=NAN, hz=NAN, particles=NAN, checks=NAN, neighbors=NAN, budget_us=NAN;
    float cohesion=NAN, separation=NAN, viscosity=NAN, gathering=NAN, group_cohesion=NAN, pressure=NAN, max_delta=NAN;
};
inline void apply(Config& c,const Tuning& t,float rest_spacing) {
    auto set=[](float v,float lo,float hi,float& out){ if(std::isfinite(v)) out=std::max(lo,std::min(hi,v)); };
    auto count=[](float v,unsigned lo,unsigned hi,unsigned& out){ if(std::isfinite(v)) out=(unsigned)std::max<float>((float)lo,std::min<float>((float)hi,v)); };
    c.spacing=rest_spacing;
    if(std::isfinite(t.separation_distance)) c.spacing=rest_spacing*std::max(0.f,std::min(4.f,t.separation_distance));
    set(t.separation_speed,0,20,c.separation_speed); set(t.hz,1,60,c.hz);
    count(t.particles,64,65536,c.particles); count(t.checks,256,1u<<22,c.checks); count(t.neighbors,1,64,c.neighbors);
    count(t.budget_us,0,20000,c.budget_us);
    set(t.cohesion,0,50,c.cohesion); set(t.separation,0,200,c.separation); set(t.viscosity,0,50,c.viscosity);
    set(t.gathering,0,10,c.gathering); set(t.group_cohesion,0,50,c.group_cohesion); set(t.pressure,0,64,c.pressure);
    set(t.max_delta,.01f,10,c.max_delta);
}
struct Stats { unsigned visited=0,checks=0,neighbors=0,grid_dropped=0,group_cells=0,grid_visited=0,gathered=0,gather_samples=0; bool limited=false;
    unsigned overlaps=0,separated=0; uint64_t separation_us=0; };
inline Vec3 add(Vec3 a,Vec3 b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline Vec3 mul(Vec3 a,float s) { return {a.x*s,a.y*s,a.z*s}; }
inline Vec3 sub(Vec3 a,Vec3 b) { return add(a,mul(b,-1)); }
inline float dot(Vec3 a,Vec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
using settled_liquid::finite;
inline bool finite(Vec3 a) { return finite(a.x)&&finite(a.y)&&finite(a.z); }
inline Vec3 limit(Vec3 v,float maximum) {
    float d=dot(v,v); return d>maximum*maximum?mul(v,maximum/std::sqrt(d)):v;
}
inline Vec3 unit_normal(Vec3 v) {
    float n2=dot(v,v); return finite(v)&&finite(n2)&&n2>1e-8f?mul(v,1/std::sqrt(n2)):Vec3{};
}
inline bool compatible(Vec3 a,Vec3 b,Vec3 delta,float plane_gap) {
    // Contacts on opposing surfaces / different floor heights must not form
    // one attraction group. Uncontacted particles can still join a puddle.
    return dot(a,a)==0 || dot(b,b)==0 || (dot(a,b)>.75f && std::fabs(dot(delta,a))<=plane_gap);
}
class Solver {
    static const unsigned per_cell=16,probes=8;
    struct Cell {
        int x=0,y=0,z=0; uint32_t stamp=0,n=0,members=0; unsigned points[per_cell]={};
        Vec3 position{},velocity{},normal{}; bool mixed=false;
    };
    std::vector<Cell> grid;
    std::vector<Cell> gather_grid;
    std::vector<Vec3> corrections;
    std::vector<uint32_t> included;
    std::vector<std::pair<uint64_t,uint32_t>> sep_cells; std::vector<Vec3> sep_push; std::vector<uint8_t> sep_seen;
    std::unordered_map<uint64_t,std::pair<uint32_t,uint32_t>> sep_ranges;
    uint32_t epoch=0,phase=0; unsigned cursor=0,gather_cursor=0;
    using Clock=std::chrono::steady_clock;
    static uint32_t hash(int x,int y,int z) {
        uint32_t h=uint32_t(x)*73856093u ^ uint32_t(y)*19349663u ^ uint32_t(z)*83492791u;
        h^=h>>16; h*=0x7feb352du; return h^(h>>15);
    }
    bool cell(Vec3 p,int& x,int& y,int& z,float width=0) const {
        if(!finite(p)) return false;
        if(width<=0) width=config.radius*config.spacing_scale;
        float a=std::floor(p.x/width),b=std::floor(p.y/width),c=std::floor(p.z/width);
        if(std::fabs(a)>1e8f || std::fabs(b)>1e8f || std::fabs(c)>1e8f) return false;
        x=int(a); y=int(b); z=int(c); return true;
    }
    Cell* find(int x,int y,int z,bool insert) {
        unsigned h=hash(x,y,z),mask=(unsigned)grid.size()-1;
        for(unsigned i=0;i<probes;++i) {
            Cell& c=grid[(h+i)&mask];
            if(c.stamp!=epoch) {
                if(!insert) return nullptr;
                c.stamp=epoch; c.x=x; c.y=y; c.z=z; c.n=c.members=0;
                c.position=c.velocity=c.normal={}; c.mixed=false; return &c;
            }
            if(c.x==x && c.y==y && c.z==z) return &c;
        }
        return nullptr;
    }
public:
    Config config; Stats last;
    explicit Solver(Config c=Config()) : config(c) {
        if(!std::isfinite(c.hz)||c.hz<1||c.hz>60||!std::isfinite(c.radius)||c.radius<=0||
           !std::isfinite(c.max_delta)||c.max_delta<=0||!c.particles||!c.checks||!c.neighbors||
           !(c.rest_fraction>0 && c.rest_fraction<1)||!(c.density_fraction>0 && c.density_fraction<=1)||
           !std::isfinite(c.spacing_scale)||c.spacing_scale<=0)
            throw std::invalid_argument("Invalid goo interaction configuration");
    }
    // Full separation pass over all goo (no sampling: dense piles are exactly what sampling misses). Obstacles are goo that
    // does not move this pass (sleeping or dozing): it pushes, it is not pushed. Adds a velocity change that moves about half
    // of each overlap per pass, never more than separation_speed along the push and never into the contact surface.
    // Cells of the rest spacing, sorted once; each pair is visited once from the lower cell (13 forward neighbours + own).
    // crowded[i]: point i had an overlap this pass (the pool keeps crowded goo from sleeping).
    std::vector<uint8_t> crowded;
    void separate(const std::vector<Point>& points,const std::vector<Vec3>& obstacles,float dt,std::vector<Vec3>& push) {
        const auto started=Clock::now();
        const unsigned count=(unsigned)points.size(),total=count+(unsigned)obstacles.size();
        push.assign(count,Vec3{}); crowded.assign(count,0); sep_seen.assign(count,0);
        const float d0=config.spacing,d2=d0*d0;
        auto at=[&](uint32_t i){ return i<count?points[i].position:obstacles[i-count]; };
        auto pack=[](int64_t a,int64_t b,int64_t c){ return (uint64_t(a&0x1fffff)<<42)|(uint64_t(b&0x1fffff)<<21)|uint64_t(c&0x1fffff); };
        sep_cells.clear(); sep_cells.reserve(total);
        for(uint32_t i=0;i<total;++i) {
            const Vec3 q=at(i); if(!finite(q)) continue;
            const float a=std::floor(q.x/d0),b=std::floor(q.y/d0),c=std::floor(q.z/d0);
            if(std::fabs(a)>1e6f||std::fabs(b)>1e6f||std::fabs(c)>1e6f) continue;
            sep_cells.push_back({pack(int64_t(a),int64_t(b),int64_t(c)),i});
        }
        std::sort(sep_cells.begin(),sep_cells.end());
        sep_ranges.clear(); sep_ranges.reserve(sep_cells.size());
        for(uint32_t k=0;k<sep_cells.size();) { uint32_t e=k; while(e<sep_cells.size() && sep_cells[e].first==sep_cells[k].first) ++e;
            sep_ranges.emplace(sep_cells[k].first,std::make_pair(k,e)); k=e; }
        static const int fwd[13][3]={{1,0,0},{-1,1,0},{0,1,0},{1,1,0},{-1,-1,1},{0,-1,1},{1,-1,1},{-1,0,1},{0,0,1},{1,0,1},{-1,1,1},{0,1,1},{1,1,1}};
        auto unpack=[](uint64_t k,int shift){ int64_t v=int64_t((k>>shift)&0x1fffff); return v>=0x100000?v-0x200000:v; };
        auto pair=[&](uint32_t i,uint32_t j) {
            const bool mi=i<count,mj=j<count; if(!mi && !mj) return;
            if((!mi || sep_seen[i]>=64) && (!mj || sep_seen[j]>=64)) return;
            Vec3 d=sub(at(i),at(j)); const float r2=dot(d,d);
            if(!(r2<d2)) return;
            ++last.overlaps;
            const float r=std::sqrt(r2); Vec3 dir;
            if(r>1e-6f) dir=mul(d,1/r);
            else { // exact overlap: a fixed direction per pair
                const unsigned axis=hash(int(std::min(i,j)),int(std::max(i,j)),1)%3;
                dir=axis==0?Vec3{1,0,0}:(axis==1?Vec3{0,1,0}:Vec3{0,0,1});
            }
            const float share=(mi && mj)?.5f:1.f,depth=d0-r;
            if(mi && sep_seen[i]<64) { push[i]=add(push[i],mul(dir,depth*share)); ++sep_seen[i]; crowded[i]=1; }
            if(mj && sep_seen[j]<64) { push[j]=sub(push[j],mul(dir,depth*share)); ++sep_seen[j]; crowded[j]=1; }
        };
        for(const auto& cell:sep_ranges) {
            const uint32_t b0=cell.second.first,e0=cell.second.second;
            for(uint32_t x=b0;x<e0;++x) for(uint32_t y=x+1;y<e0;++y) pair(sep_cells[x].second,sep_cells[y].second);
            const int64_t cx=unpack(cell.first,42),cy=unpack(cell.first,21),cz=unpack(cell.first,0);
            for(const auto& o:fwd) {
                auto it=sep_ranges.find(pack(cx+o[0],cy+o[1],cz+o[2])); if(it==sep_ranges.end()) continue;
                for(uint32_t x=b0;x<e0;++x) for(uint32_t y=it->second.first;y<it->second.second;++y) pair(sep_cells[x].second,sep_cells[y].second);
            }
        }
        for(unsigned i=0;i<count;++i) {
            if(!sep_seen[i]) continue;
            Vec3 sum=push[i]; push[i]=Vec3{};
            const Vec3 normal=unit_normal(points[i].normal);
            if(dot(normal,normal)>0) { const float in=dot(sum,normal); if(in<0) sum=sub(sum,mul(normal,in)); }
            const float length=std::sqrt(dot(sum,sum)); if(!(length>1e-6f)) continue;
            const Vec3 u=mul(sum,1/length);
            const float target=std::min(config.separation_speed,.5f*length/dt),along=dot(points[i].velocity,u);
            if(target>along) { push[i]=mul(u,target-std::max(0.f,along)); ++last.separated; }
        }
        last.separation_us=(uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-started).count();
    }
    void step(const std::vector<Point>& points,float dt,std::vector<Delta>& out,const std::vector<Vec3>& obstacles={}) {
        last=Stats{}; out.clear();
        if(points.size()<2 || !std::isfinite(dt) || dt<=0) return;
        if(config.spacing>0) separate(points,obstacles,dt,sep_push); else { sep_push.clear(); crowded.clear(); }
        unsigned size=32; while(size<points.size()*2 && size<16384) size*=2;
        if(grid.size()!=size) { grid.resize(size); for(auto& c:grid)c.stamp=0; }
        if(included.size()!=points.size()) included.resize(points.size(),0);
        if(++epoch==0) { for(auto& c:grid)c.stamp=0; for(auto& c:gather_grid)c.stamp=0;
            std::fill(included.begin(),included.end(),0); ++epoch; }
        ++phase; auto started=Clock::now();
        auto expired=[&](){ return config.budget_us &&
            std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-started).count()>=config.budget_us; };
        const unsigned count=(unsigned)points.size(),offset=(phase*2654435761u)%count;
        corrections.assign(count,Vec3{});
        if(config.gathering>0) {
            // One hash lookup per contact instead of a 27-cell pair search.
            // Move the broad grid each pass so its boundaries cannot leave
            // adjacent patches permanently disconnected. No persistent IDs.
            grid.swap(gather_grid);
            if(grid.size()!=size) { grid.resize(size); for(auto& c:grid)c.stamp=0; }
            const float width=config.radius*config.spacing_scale*4;
            Vec3 shift{width*float((phase*3)%11)/11, width*float((phase*7)%13)/13,0};
            unsigned samples=std::min(count,std::max(512u,std::min(4096u,config.particles)));
            auto fraction_expired=[&](unsigned numerator) { return config.budget_us &&
                std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-started).count()>=config.budget_us*numerator/4; };
            unsigned index=offset,remainder=0; bool contacts=false;
            for(unsigned k=0;k<samples;++k) {
                unsigned i=index; index+=count/samples; remainder+=count%samples;
                if(remainder>=samples) { ++index; remainder-=samples; } if(index>=count) index-=count;
                const Point& p=points[i]; int x,y,z; Vec3 normal=unit_normal(p.normal);
                if(dot(normal,normal)>0 && finite(p.velocity) && dot(p.velocity,p.velocity)<1 && cell(add(p.position,shift),x,y,z,width)) {
                    Cell* c=find(x,y,z,true);
                    if(c) {
                        contacts=true;
                        if(!c->members) c->normal=normal;
                        else if(dot(c->normal,normal)<.75f) c->mixed=true;
                        c->position=add(c->position,mul(sub(p.position,c->position),1.f/++c->members));
                    }
                }
                ++last.gather_samples;
                if((k&127)==127 && fraction_expired(1)) { last.limited=true; break; }
            }
            const unsigned start=gather_cursor%count;
            const unsigned queries=std::min(count,std::max(2048u,config.particles*4));
            for(unsigned k=0;contacts && k<queries;++k) {
                if((k&63)==0 && fraction_expired(2)) { last.limited=true; break; }
                unsigned i=(start+k)%count; gather_cursor=(i+1)%count;
                const Point& p=points[i]; Vec3 normal=unit_normal(p.normal); int x,y,z;
                if(dot(normal,normal)==0 || !finite(p.velocity) || dot(p.velocity,p.velocity)>=1 ||
                   !cell(add(p.position,shift),x,y,z,width)) continue;
                Cell* c=find(x,y,z,false);
                if(!c || c->mixed || !c->members) continue;
                Vec3 d=sub(c->position,p.position);
                if(!compatible(normal,c->normal,d,config.radius*config.contact_fraction)) continue;
                d=sub(d,mul(normal,dot(d,normal)));
                // A group center is not another droplet: leave a wider quiet
                // zone around it instead of pulling the whole pool to one spot.
                float distance=std::sqrt(dot(d,d)),rest=2*config.radius*config.spacing_scale*config.rest_fraction;
                if(distance<=rest || distance>width) continue;
                // A bounded target surface speed survives contact friction;
                // tiny infrequent acceleration impulses did not. Fast grenade
                // motion is excluded above and the native collision stays on.
                Vec3 desired=mul(d,std::min(.45f,6*(distance-rest))/distance);
                Vec3 velocity=sub(p.velocity,mul(normal,dot(p.velocity,normal)));
                corrections[i]=limit(mul(sub(mul(desired,p.pull_scale),velocity),.35f*config.gathering),config.max_delta);
                ++last.gathered;
            }
            grid.swap(gather_grid);
            // Separate epochs prevent the fine grid seeing old coarse cells.
            if(++epoch==0) { for(auto& c:grid)c.stamp=0; for(auto& c:gather_grid)c.stamp=0;
                std::fill(included.begin(),included.end(),0); ++epoch; }
        }
        const unsigned take=std::min(count,std::max(512u,config.particles*2));
        unsigned index=offset,spread=0;
        // Cell occupancy and hash probing are bounded even when a grenade puts
        // every particle at the same position. Rotate samples between passes.
        for(unsigned k=0;k<take;++k) {
            unsigned i=index; index+=count/take; spread+=count%take;
            if(spread>=take) { ++index; spread-=take; }
            if(index>=count) index-=count;
            ++last.grid_visited; int x,y,z;
            if(!finite(points[i].velocity)||!cell(points[i].position,x,y,z)) continue;
            Cell* c=find(x,y,z,true);
            if(c) {
                // All grid samples contribute to one coarse centroid even
                // when its detailed sample is full. No persistent ID links.
                included[i]=epoch;
                float a=1.f/++c->members;
                c->position=add(c->position,mul(sub(points[i].position,c->position),a));
                c->velocity=add(c->velocity,mul(sub(limit(points[i].velocity,100),c->velocity),a));
                Vec3 normal=unit_normal(points[i].normal);
                if(dot(normal,normal)>0) {
                    if(dot(c->normal,c->normal)==0) c->normal=normal;
                    else if(dot(normal,c->normal)<.75f) c->mixed=true;
                }
                if(c->n<per_cell) c->points[c->n++]=i;
                else ++last.grid_dropped;
            } else ++last.grid_dropped;
            // Reserve half the soft deadline for actual corrections instead
            // of repeatedly spending the entire pass just rebuilding a grid.
            if((k&127)==127 && config.budget_us &&
               std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-started).count()>=config.budget_us*(config.gathering>0?3:2)/4) {
                last.limited=true; break;
            }
        }
        if(take<count) last.limited=true;
        const float h=config.radius*config.spacing_scale,reach=h*h,group_reach=reach*config.group_reach*config.group_reach;
        const float effective_dt=std::min(.25f,dt*std::max(1.f,float(count)/config.particles));
        const unsigned start=cursor%count;
        for(unsigned k=0;k<count && last.visited<config.particles;++k) {
            if(last.checks>=config.checks || ((k&31)==0 && expired())) { last.limited=true; break; }
            unsigned i=(start+k)%count; ++last.visited; cursor=(i+1)%count;
            const Point& p=points[i]; int x,y,z;
            if(!finite(p.velocity)||!cell(p.position,x,y,z)) continue;
            Vec3 force{},repulsion{},attraction{},group_force{},pressure_direction{};
            const Vec3 normal=unit_normal(p.normal);
            float weight=0,repel_weight=0,group_weight=0,density=1; unsigned neighbors=0,attempts=0;
            for(unsigned n=0;n<27 && last.checks<config.checks;++n) {
                // Dense cells already supply a full detailed sample. Three
                // rotating cells suffice there; do not spend the whole time
                // budget probing 24 more cells for the same crowded group.
                if(n>=3 && (neighbors>=config.neighbors || attempts>=32)) break;
                // Always consider the local cell, rotate the remaining 26.
                unsigned other=(n+phase-1)%26,o=n==0?13:(other>=13?other+1:other);
                Cell* c=find(x+int(o%3)-1,y+int((o/3)%3)-1,z+int(o/9)-1,false);
                if(!c) continue;
                if((config.group_cohesion>0 || config.group_viscosity>0) && !c->mixed) {
                    unsigned members=c->members; Vec3 center=c->position,velocity=c->velocity;
                    // Exclude self from the local cell's centroid and mean speed.
                    if(o==13 && included[i]==epoch && members>1) {
                        center=add(p.position,mul(sub(center,p.position),float(members)/(members-1)));
                        velocity=add(limit(p.velocity,100),mul(sub(velocity,limit(p.velocity,100)),float(members)/(members-1)));
                        --members;
                    } else if(o==13 && included[i]==epoch) members=0;
                    if(members) {
                        ++last.checks; Vec3 d=sub(center,p.position); float d2=dot(d,d);
                        if(finite(d2) && d2<group_reach && compatible(normal,c->normal,d,config.radius*config.contact_fraction)) {
                            float w=1-d2/group_reach,gw=std::min(16u,members)*w*w;
                            float distance=std::sqrt(d2);
                            float pull=distance>1e-6f?std::max(0.f,1-2*h*config.rest_fraction/distance):0;
                            Vec3 f=mul(d,config.group_cohesion*pull*p.pull_scale/h);
                            f=add(f,mul(limit(sub(velocity,limit(p.velocity,100)),1),config.group_viscosity));
                            group_force=add(group_force,mul(f,gw)); group_weight+=gw; ++last.group_cells;
                        }
                    }
                }
                for(unsigned q=0;q<c->n && neighbors<config.neighbors && attempts<32 && last.checks<config.checks;++q) {
                    if(last.checks>=config.checks) break;
                    unsigned j=c->points[(q+phase)%c->n]; if(j==i) continue;
                    ++last.checks; ++attempts;
                    Vec3 d=sub(points[j].position,p.position); float d2=dot(d,d);
                    if(!finite(d2)||d2>=reach) continue;
                    float distance=std::sqrt(d2),t=distance/h,w=1-t; Vec3 direction;
                    if(distance>1e-6f) direction=mul(d,1/distance);
                    else { // Antisymmetric finite separation for exact overlaps.
                        unsigned axis=hash(int(std::min(p.id,points[j].id)),int(std::max(p.id,points[j].id)),0)%3;
                        float sign=p.id<points[j].id?1.f:-1.f;
                        direction=axis==0?Vec3{sign,0,0}:(axis==1?Vec3{0,sign,0}:Vec3{0,0,sign});
                    }
                    if(t<config.rest_fraction) {
                        repulsion=sub(repulsion,mul(direction,config.separation*(1-t/config.rest_fraction)*w));
                        repel_weight+=w;
                    }
                    bool connected=compatible(normal,unit_normal(points[j].normal),d,config.radius*config.contact_fraction);
                    if(connected) {
                        if(t>=config.rest_fraction)
                            attraction=add(attraction,mul(direction,config.cohesion*p.pull_scale*(t-config.rest_fraction)/(1-config.rest_fraction)*w));
                        attraction=add(attraction,mul(limit(sub(points[j].velocity,p.velocity),1.f),config.viscosity*w));
                    }
                    if(config.pressure>0) {
                        // Compact kernel density estimate from the same bounded
                        // neighborhood. Compression adds outward pressure;
                        // cohesion handles sparse regions without tensile forces.
                        float dw=std::max(0.f,1-t*config.spacing_scale/config.density_fraction);
                        density+=dw*dw*dw;
                        pressure_direction=sub(pressure_direction,mul(direction,dw*dw));
                    }
                    weight+=w; ++neighbors; ++last.neighbors;
                }
            }
            if(weight<=0 && group_weight<=0) continue;
            if(config.pressure>0) {
                float compression=std::min(2.f,std::max(0.f,(density-3.f)/3.f));
                force=add(force,mul(pressure_direction,config.pressure*compression));
            }
            attraction=mul(attraction,1/std::max(1.f,weight));
            if(group_weight>0) attraction=add(attraction,mul(group_force,1/group_weight));
            // Cohesion/smoothing on contacted particles is tangential, so the
            // group cannot lift a settled puddle into a ball. Native forces
            // still lift it normally when a grenade acts on the pool.
            if(dot(normal,normal)>0) attraction=sub(attraction,mul(normal,dot(attraction,normal)));
            // Farther attractive neighbors must not dilute short-range
            // repulsion, otherwise a crowded group can collapse into beads.
            Vec3 acceleration=add(mul(force,1/std::max(1.f,weight)),attraction);
            acceleration=add(acceleration,mul(repulsion,1/std::max(1.f,repel_weight)));
            Vec3 dv=limit(mul(acceleration,effective_dt),config.max_delta);
            // Let native collision own the surface; never pull into its normal.
            if(finite(p.normal)) { float n2=dot(p.normal,p.normal),inward=dot(dv,p.normal);
                if(n2>1e-8f && inward<0) dv=sub(dv,mul(p.normal,inward/n2)); }
            if(finite(dv)) corrections[i]=limit(add(corrections[i],dv),config.max_delta);
        }
        // Separation on top of the capped cohesion correction: it holds the spacing, cohesion only shapes within it.
        if(sep_push.size()==count) for(unsigned i=0;i<count;++i) if(finite(sep_push[i])) corrections[i]=add(corrections[i],sep_push[i]);
        for(unsigned i=0;i<count;++i) if(finite(corrections[i]) && dot(corrections[i],corrections[i])>1e-12f)
            out.push_back({points[i].id,corrections[i]});
        if(last.visited<count) last.limited=true;
    }
};
}
