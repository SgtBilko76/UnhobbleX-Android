// Included inside ux_fluid, after Fluid's baseline solver. Mode 3 optimizes appearance rather than matching PhysX motion.
inline void Fluid::visual_step(float dt) {
    const uint32_t count=(uint32_t)cur_.size();
    const float H=h(),H2=H*H,space=spacing(),rc=cfg.coll_dist_mult*space;
    const float budget=std::max(.25f,cfg.visual.budget_ms);
    // A soft CPU budget: reduce interaction detail first, then the simulation rate. Rendering and lifetimes still run each fetch.
    const float quality=clampf(budget/std::max(budget,visual_cost_),.125f,1.f);
    const float hz=quality<.35f?15.f:quality<.65f?20.f:cfg.visual.hz;
    const float period=1/std::max(1.f,hz);
    visual_stats.hz=hz;
    for (P& p:cur_) { p.age+=dt; visual_[p.id].render_elapsed+=dt; visual_[p.id].pending+=dt; }
    visual_pending_+=dt;
    // A force must reach the particle at the next fetch even when the regular simulation tick is skipped.
    bool forced=false; for (const P& p:cur_) forced|=push_[p.id]!=0;
    if (visual_pending_+1e-6f<period && !forced) { ++visual_stats.skipped; return; }
    visual_pending_=std::fmod(visual_pending_,period); ++visual_tick_; ++visual_stats.ticks;
    const auto start=std::chrono::steady_clock::now(); lap();
    const uint64_t geometry=world?world->geometry_epoch():0,motion=world?world->motion_epoch():0;
    const V3 gravity=(cfg.flags&FF_DISABLE_GRAVITY)?V3{0,0,0}:cfg.gravity;
    const V3 acceleration=gravity+cfg.ext_acc;
    const bool acceleration_changed=dot(acceleration-visual_acceleration_,acceleration-visual_acceleration_)>1e-6f;
    visual_acceleration_=acceleration;
    const uint32_t cap=std::max(1u,(uint32_t)(cfg.visual.sph_limit*quality));
    const uint32_t neighbour_cap=std::max(4u,(uint32_t)(cfg.visual.neighbours*quality));
    visual_stats.neighbour_cap=neighbour_cap;
    visual_active_.clear(); visual_sph_.assign(count,0); visual_update_.assign(count,0); visual_dt_.resize(count);
    // Static geometry changes invalidate puddles. Dynamic objects are checked locally at a staggered, reduced rate below.
    for (uint32_t i=0;i<count;++i) {
        P& p=cur_[i]; VisualState& q=visual_[p.id];
        if (q.geometry!=geometry || push_[p.id] || acceleration_changed) {
            q.sleeping=false; q.grounded=false; q.idle=0; q.geometry=geometry;
        }
        if (!q.sleeping) visual_active_.push_back(i);
    }
    // The grid holds moving particles only: sleeping puddles contribute no pressure or viscosity work.
    uint32_t size=16; while (size<visual_active_.size()*2) size<<=1;
    bucket_start_.assign(size+1,0); bucket_items_.resize(visual_active_.size());
    for (uint32_t i:visual_active_) ++bucket_start_[bucket(cur_[i].x,H)+1];
    for (uint32_t b=0;b<size;++b) bucket_start_[b+1]+=bucket_start_[b];
    visual_fill_.assign(bucket_start_.begin(),bucket_start_.end()-1);
    for (uint32_t i:visual_active_) bucket_items_[visual_fill_[bucket(cur_[i].x,H)]++]=i;
    auto neighbours=[&](uint32_t i,uint32_t limit,auto&& fn) {
        const V3 x=cur_[i].x; uint32_t seen[27],ns=0,found=0;
        for (int dx=-1;dx<=1;++dx) for (int dy=-1;dy<=1;++dy) for (int dz=-1;dz<=1;++dz) {
            const uint32_t b=bucket(x+V3{dx*H,dy*H,dz*H},H); bool duplicate=false;
            for (uint32_t k=0;k<ns;++k) duplicate|=seen[k]==b;
            if (duplicate) continue; seen[ns++]=b;
            for (uint32_t k=bucket_start_[b];k<bucket_start_[b+1];++k) {
                const uint32_t j=bucket_items_[k]; if (i==j) continue;
                const V3 d=x-cur_[j].x; const float r2=dot(d,d);
                if (r2<H2) { fn(j,d,r2); if (++found>=limit) return; }
            }
        }
    };
    visual_stats.sleeping=visual_stats.active=visual_stats.sph=0;
    for (uint32_t i=0;i<count;++i) {
        P& p=cur_[i]; VisualState& q=visual_[p.id];
        if (q.sleeping && (visual_tick_+p.id)%8==0) {
            bool wake=false;
            neighbours(i,8,[&](uint32_t j,V3,float) { wake|=dot(cur_[j].v,cur_[j].v)>space*space*4; });
            if (world && (cfg.collision_method&COLLIDE_DYNAMIC) && q.motion!=motion) {
                V3 x=p.x; Contact c;
                wake|=world->deepest(x,x,rc,COLLIDE_DYNAMIC,c,false); q.motion=motion;
            }
            if (wake) { q.sleeping=false; q.idle=0; }
        }
        if (q.sleeping) { ++visual_stats.sleeping; q.pending=0; continue; }
        ++visual_stats.active;
        const bool slow=p.age>cfg.visual.fresh_time && dot(p.v,p.v)<space*space*4 && !push_[p.id];
        const float interval=slow?1/std::max(1.f,std::min(cfg.visual.slow_hz,hz*.5f)):period;
        if (q.pending+1e-6f<interval && !push_[p.id]) continue;
        visual_update_[i]=1; visual_dt_[i]=std::min(q.pending,1/15.f);
    }
    // Fresh particles get the detailed workload first. Older moving particles get the remaining slots.
    if (cfg.method&SPH) for (int pass=0;pass<2;++pass) for (uint32_t i:visual_active_) {
        if (visual_stats.sph>=cap) break;
        if (visual_update_[i] && ((cur_[i].age<cfg.visual.fresh_time)==(pass==0))) { visual_sph_[i]=1; ++visual_stats.sph; }
    }
    const float m=mass(),pi=3.14159265f,poly6=315/(64*pi*std::pow(H,9.f));
    const float spiky=-45/(pi*std::pow(H,6.f)),visc=45/(pi*std::pow(H,6.f));
    dens_.assign(count,cfg.rest_density);
    pool_->run(count,256,[&](uint32_t b,uint32_t e) {
        for (uint32_t i=b;i<e;++i) if (visual_sph_[i]) {
            float sum=H2*H2*H2;
            neighbours(i,neighbour_cap,[&](uint32_t,V3,float r2) { const float w=H2-r2; sum+=w*w*w; });
            dens_[i]=std::max(cfg.rest_density*.1f,m*poly6*sum);
        }
    });
    times.density+=lap(); next_=cur_; target_.resize(count);
    pool_->run(count,256,[&](uint32_t b,uint32_t e) {
        for (uint32_t i=b;i<e;++i) if (visual_update_[i]) {
            P p=cur_[i]; VisualState& q=visual_[p.id]; const float tick_dt=visual_dt_[i];
            q.previous=display_position(p); q.render_elapsed=0; q.render_duration=q.pending; q.pending=0;
            V3 acc=gravity+cfg.ext_acc; p.flags=0; p.n={0,0,0}; p.density=dens_[i];
            if (visual_sph_[i]) {
                const float pressure=std::max(0.f,cfg.stiffness*(dens_[i]-cfg.rest_density)); V3 force{0,0,0};
                neighbours(i,neighbour_cap,[&](uint32_t j,V3 d,float r2) {
                    if (r2<1e-12f) return; const float r=std::sqrt(r2),k=H-r;
                    const float other=std::max(0.f,cfg.stiffness*(dens_[j]-cfg.rest_density));
                    force=force-d*(m*(pressure+other)/(2*dens_[i]*dens_[j])*spiky*k*k/r);
                    force=force+(cur_[j].v-p.v)*(cfg.viscosity*m/(dens_[i]*dens_[j])*visc*k);
                });
                acc=acc+force*(100/(cfg.rest_ppm*cfg.rest_ppm));
            } else if ((cfg.method&SPH) && p.age<3) {
                // Cheap local separation gives older goo some spread without pressure/density evaluation.
                neighbours(i,4,[&](uint32_t,V3 d,float r2) { if (r2>1e-8f && r2<space*space) acc=acc+d*(2*(space*space-r2)/(space*space)); });
            }
            V3 dv=acc*tick_dt;
            if (push_[p.id]) {
                const V3 f=push_force_[p.id]; const uint32_t mode=push_mode_[p.id];
                dv=dv+(mode==ACCELERATION?f*tick_dt:mode==FORCE?f*(tick_dt/m):mode==IMPULSE||mode==SMOOTH_IMPULSE?f*(1/m):f);
                push_[p.id]=0;
            }
            p.v=(p.v+dv)*std::max(0.f,1-cfg.damping*tick_dt);
            V3 move=p.v*tick_dt; const float length=len(move),limit_d=cfg.motion_mult*space;
            if (length>limit_d) { move=move*(limit_d/length); p.v=move*(1/tick_dt); p.flags|=FP_MOTION_LIMIT; }
            next_[i]=p; target_[i]=p.x+move;
        }
    });
    times.forces+=lap(); std::atomic<uint32_t> cached{0};
    pool_->run(count,256,[&](uint32_t b,uint32_t e) {
        for (uint32_t i=b;i<e;++i) if (visual_update_[i]) {
            P p=next_[i]; VisualState& q=visual_[p.id]; V3 x=target_[i]; Contact c;
            q.contact_age+=visual_dt_[i]; const V3 delta=x-q.contact;
            const V3 lateral=delta-q.normal*dot(delta,q.normal);
            const bool reuse=q.grounded && q.geometry==geometry && q.contact_age<.2f && dot(lateral,lateral)<space*space*.25f && dot(p.v,q.normal)<=.1f;
            bool grounded=false;
            auto respond=[&](const Contact& hit) {
                x=x+hit.n*hit.depth; const float vn=dot(p.v,hit.n);
                V3 tangent=p.v-hit.n*vn;
                const bool floor=!hit.dynamic && !hit.drain && dot(hit.n,gravity)<-len(gravity)*.6f;
                // Old goo should settle even in BL2's strong gravity: a small restitution coefficient can still keep it bouncing.
                const float rest=hit.dynamic?cfg.rest_dyn:(floor && p.age>cfg.visual.fresh_time?0.f:std::min(.15f,cfg.rest_static));
                const float friction=hit.dynamic?cfg.dfric_dyn:std::max(.15f,cfg.dfric_static);
                p.v=tangent*std::max(0.f,1-friction)+hit.n*(vn<0?-vn*rest:vn);
                p.n=hit.n; p.flags|=hit.dynamic?FP_DYNAMIC:FP_STATIC;
                if (hit.drain) p.flags|=kDrained;
                if (floor) {
                    grounded=true; q.normal=hit.n;
                    if (!reuse) { q.contact=x; q.contact_age=0; }
                }
            };
            if (reuse) { respond(Contact{q.normal,std::max(0.f,-dot(delta,q.normal)),false,false}); ++cached; }
            // Cached floor contacts skip mesh traversal, but nearby primitive walls and drains still have to collide.
            const uint32_t methods=cfg.collision_method;
            const bool fast=dot(x-p.x,x-p.x)>rc*rc*4;
            const int iterations=fast?3:1;
            for (int it=0;it<iterations && world && methods && world->deepest(p.x,x,rc,methods,c,fast,!reuse);++it) {
                respond(c); if (c.drain) break;
            }
            q.grounded=grounded; q.geometry=geometry; q.motion=motion;
            if (grounded && dot(p.v,p.v)<space*space && p.age>.25f) q.idle+=visual_dt_[i]; else q.idle=0;
            if (q.idle>=cfg.visual.sleep_delay && !(p.flags&kDrained)) { q.sleeping=true; p.v={0,0,0}; }
            if (cfg.flags&FF_PROJECT) { const V3 n=cfg.projection.n; x=x-n*(dot(n,x)+cfg.projection.d); p.v=p.v-n*dot(p.v,n); }
            p.x=x; next_[i]=p;
        }
    });
    times.collide+=lap(); visual_stats.cached_contacts+=cached.load(); cur_.swap(next_);
    const float cost=(float)std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    visual_cost_=visual_cost_?visual_cost_*.9f+cost*.1f:cost;
}
