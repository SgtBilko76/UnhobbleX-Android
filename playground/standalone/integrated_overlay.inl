// Native OpenGL presentation of the exact same portable cards and glyphs used
// by the main overlay. All sampling/rasterization runs on the UI thread.
// Mean time of the last 64 physics steps (about a second of play). The overlay's physics FPS is steps per second
// worked out from it: a slow step among them counts for what it costs, so hitches show, and one step does not
// move the number. Fewer than 8 steps (just after a reset) give 0; the caller then keeps the last reading.
template<class State>double recentStepMS(const State& state){
    const unsigned n=std::min<unsigned>({64u,state.historyCount,unsigned(state.history.size())});if(n<8)return 0;
    double sum=0;for(unsigned i=0;i<n;++i)sum+=state.history[(state.historyCount-1-i)%state.history.size()];
    return sum/n;
}
struct IntegratedOverlay {
    GLuint texture=0,atlas[3]{};int tw=0,th=0,mode=OVL_MODE_SIMPLE;bool visible=true;
    struct Glyph{int x,y,w,h,advance;float u,v;};Glyph glyphs[3][96]{};
    std::array<OvlFrame,4096> frames{};unsigned total=0;double last=0,refresh=0,previousHaul=0;OvlHaul haul{};
    std::vector<unsigned> pixels;std::vector<float> coreLoads;double cpu=-1,process=-1,top=-1;
    unsigned lastStep=0,lastFrames=0;double stepShare=0;
    struct CpuTime {LARGE_INTEGER idle,kernel,user,dpc,interrupt;ULONG interrupts;};std::vector<CpuTime> previousCores;
    ULONGLONG oldIdle=0,oldKernel=0,oldUser=0,oldProcess=0;
    static ULONGLONG number(FILETIME f){return (ULONGLONG(f.dwHighDateTime)<<32)|f.dwLowDateTime;}
    void sample(){
        FILETIME idle,kernel,user,created,exited,pk,pu;
        if(GetSystemTimes(&idle,&kernel,&user) && GetProcessTimes(GetCurrentProcess(),&created,&exited,&pk,&pu)){
            ULONGLONG i=number(idle),k=number(kernel),u=number(user),p=number(pk)+number(pu),delta=k-oldKernel+u-oldUser;
            if(oldKernel && delta){cpu=std::clamp(1.-double(i-oldIdle)/delta,0.,1.);process=std::clamp(double(p-oldProcess)/delta,0.,1.);}
            oldIdle=i;oldKernel=k;oldUser=u;oldProcess=p;
        }
        using Query=LONG(NTAPI*)(ULONG,void*,ULONG,ULONG*);static auto query=(Query)GetProcAddress(GetModuleHandleA("ntdll.dll"),"NtQuerySystemInformation");
        SYSTEM_INFO sys;GetSystemInfo(&sys);std::vector<CpuTime> times(std::min(64u,unsigned(sys.dwNumberOfProcessors)));ULONG bytes=0;
        if(query && query(8,times.data(),ULONG(times.size()*sizeof(CpuTime)),&bytes)>=0){
            times.resize(std::min(times.size(),size_t(bytes/sizeof(CpuTime))));
            if(times.size()==previousCores.size()){coreLoads.resize(times.size());top=0;
                for(size_t i=0;i<times.size();++i){double span=double(times[i].kernel.QuadPart-previousCores[i].kernel.QuadPart+times[i].user.QuadPart-previousCores[i].user.QuadPart);
                    coreLoads[i]=span>0?float(std::clamp(1.-double(times[i].idle.QuadPart-previousCores[i].idle.QuadPart)/span,0.,1.)):0;top=std::max(top,double(coreLoads[i]));}}
            previousCores=std::move(times);
        }
    }
    void initializeFont(){
        if(atlas[0])return;const int sizes[]={14,19,26};
        for(int f=0;f<3;++f){glGenTextures(1,&atlas[f]);glBindTexture(GL_TEXTURE_2D,atlas[f]);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            std::vector<unsigned char> blank(512*288);glTexImage2D(GL_TEXTURE_2D,0,GL_ALPHA,512,288,0,GL_ALPHA,GL_UNSIGNED_BYTE,blank.data());glPixelStorei(GL_UNPACK_ALIGNMENT,1);
            for(int i=0;i<96;++i){auto& g=glyphs[f][i];const unsigned char* alpha=pg_overlay_glyph(f>0,sizes[f],i+32,&g.x,&g.y,&g.w,&g.h,&g.advance);
                int x=(i%16)*32+2,y=(i/16)*48+2;g.u=float(x)/512;g.v=float(y)/288;
                if(alpha && g.w>0 && g.h>0)glTexSubImage2D(GL_TEXTURE_2D,0,x,y,g.w,g.h,GL_ALPHA,GL_UNSIGNED_BYTE,alpha);}
        }
        glPixelStorei(GL_UNPACK_ALIGNMENT,4);glBindTexture(GL_TEXTURE_2D,0);
    }
    float textWidth(const std::string& value,int font){initializeFont();font=std::clamp(font,0,2);float w=0;for(unsigned char c:value)w+=glyphs[font][c>=32 && c<128?c-32:'?'-32].advance;return w;}
    void text(float x,float y,const std::string& value,Color tint,int font){
        initializeFont();font=std::clamp(font,0,2);float baseline=y+(font==2?26:font==1?19:14);color(tint);
        glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,atlas[font]);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glBegin(GL_QUADS);
        for(unsigned char c:value){int index=c>=32 && c<128?c-32:'?'-32;const auto& g=glyphs[font][index];
            float a=x+g.x,b=baseline+g.y,u1=g.u+float(g.w)/512,v1=g.v+float(g.h)/288;
            glTexCoord2f(g.u,g.v);glVertex2f(a,b);glTexCoord2f(u1,g.v);glVertex2f(a+g.w,b);glTexCoord2f(u1,v1);glVertex2f(a+g.w,b+g.h);glTexCoord2f(g.u,v1);glVertex2f(a,b+g.h);x+=g.advance;}
        glEnd();glDisable(GL_TEXTURE_2D);glDisable(GL_BLEND);
    }
    // Rows of the full card's SCENE block: what the physics scene holds right now, taken from the last captured render state.
    std::vector<OvlSceneStat> scene;
    template<class... A> void row(const char* label,const char* format,A... args){
        if(scene.size()>=OVL_SCENE_MAX)return;OvlSceneStat s{};strncpy(s.label,label,sizeof(s.label)-1);snprintf(s.value,sizeof(s.value),format,args...);scene.push_back(s);}
    void collectScene(){
        scene.clear();const auto& r=renderState;unsigned asleep=0,dynamic=0,running=0,clothVertices=0;
        for(unsigned i=0;i<r.count && i<r.particles.size();++i)if(r.particles[i].id&0x80000000u)++asleep;
        for(const auto& b:r.boxes)if(b.dynamic)++dynamic;
        for(const auto& s:r.stations)if(s.running)++running;
        for(const auto& c:r.curtains)clothVertices+=unsigned(c.positions.size());
        std::string name=sceneName(r.activeScene);for(char& c:name)c=c=='_'?' ':char(toupper((unsigned char)c));
        row("ENGINE","%s","JOLT");row("SCENE","%s",name.c_str());
        row("PARTICLES","%u",r.count);row("SETTLED","%u",asleep);
        row("BODIES","%u / %u",dynamic,unsigned(r.boxes.size()));row("HELD","%uW %uB",r.storedWater,r.storedBodies);
        row("EFFECTS","%u",unsigned(r.effects.size()));row("ICE SPARKS","%u",unsigned(r.iceSparks.size()));
        row("CLOTH","%u / %u V",unsigned(r.curtains.size()),clothVertices);row("GLASS BROKEN","%u",r.brokenGlass);
        row("DEMOS ON","%u / %u",running,unsigned(r.stations.size()));row("SHOTS HIT","%u / %u",r.combat.hits,r.combat.shots);
        row("ROCKS","%u",unsigned(renderState.rocks.size()));
        row("TASKS/HELP","%u / %u",r.tasksThisStep,r.helpersThisStep);row("STEP","%u",r.stepNumber);
        row("SIM TIME","%.1f S",r.simulatedSeconds);
    }
    void draw(){
        double time=now();if(!last)lastStep=renderState.stepNumber;if(last>0){auto& frame=frames[total++%frames.size()];frame.ms=float(std::min(2001.,time-last));frame.t_ms=unsigned(time);frame.flags=settings.exact?1:0;}last=time;
        if(!visible)return;
        if(!texture || time-refresh>=200){
            sample();OvlFull f{};auto& info=f.in;ovl_stats(frames.data(),unsigned(frames.size()),total,unsigned(time),10000,&info.st);
            unsigned frameDelta=total-lastFrames,stepDelta=renderState.stepNumber>=lastStep?renderState.stepNumber-lastStep:0;
            stepShare=frameDelta?double(stepDelta)/frameDelta:0;lastStep=renderState.stepNumber;lastFrames=total;
            info.hook_ok=1;info.enabled=settings.exact;info.threads=settings.exact?settings.threads:1;info.physx_ms=renderState.smoothedMS*stepShare;
            // Keep the last completed measurement across pause and mode changes;
            // the new mode replaces it as soon as its first step completes.
            if(double recent=recentStepMS(renderState);recent>0)pg_overlay_step_ms=recent;
            info.enhanced=settings.level>=2;info.promax=settings.level==3;
            info.cpu_total=cpu;info.cpu_game=process;info.cpu_top=top;info.game_cores=process<0?-1:process*coreLoads.size();
            for(unsigned i=0;i<4;++i){std::string key=playkeys::name(i);strncpy(info.keys.name[i],key.c_str(),OVL_KEY_LEN-1);}
            f.step_hz=physicsHertz();f.mode.game=OVL_GAME_NONE;f.mode.level=settings.level;f.mode.threads=info.threads;f.mode.adaptive=-1;f.mode.keys=info.keys;
            collectScene();f.scene=scene.data();f.scene_n=int(scene.size());
            std::array<float,240> steps{};std::array<unsigned char,240> flags{};unsigned n=std::min(240u,renderState.historyCount);
            for(unsigned i=0;i<n;++i){unsigned index=(renderState.historyCount-n+i)%240;steps[i]=renderState.history[index];flags[i]=renderState.historyFlags[index];}
            f.cpu=coreLoads.data();f.cpu_n=int(coreLoads.size());f.step_ms=steps.data();f.step_flags=flags.data();f.step_n=int(n);
            f.threads=info.threads;f.load_ms=renderState.smoothedMS;f.haul=&haul;ovl_haul_step(&haul,previousHaul?std::min(.5,(time-previousHaul)/1000):.2,info.st.fps_avg,f.load_ms,info.st.frame_ms>0?info.physx_ms/info.st.frame_ms:0,info.threads);previousHaul=time;
            float scale=std::clamp(float(height)/1080*1.3f,.6f,1.25f);int w=0,h=0;
            if(mode==OVL_MODE_FULL){ovl_render_full(nullptr,0,&f,scale,&w,&h);if(h>height-100)scale*=float(height-100)/h;ovl_render_full(nullptr,0,&f,scale,&w,&h);pixels.resize(size_t(w)*h);ovl_render_full(pixels.data(),int(pixels.size()),&f,scale,&w,&h);}
            else{ovl_simple_size(scale,&w,&h);pixels.resize(size_t(w)*h);ovl_render_simple(pixels.data(),int(pixels.size()),&info,scale,&w,&h);}
            if(!texture)glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,w,h,0,0x80E1,GL_UNSIGNED_BYTE,pixels.data());tw=w;th=h;refresh=time;
        }
        glViewport(0,0,width,height);glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,width,height,0,-1,1);glMatrixMode(GL_MODELVIEW);glLoadIdentity();
        glDisable(GL_DEPTH_TEST);glDisable(GL_LIGHTING);glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,texture);glColor4f(1,1,1,1);
        glBegin(GL_QUADS);glTexCoord2f(0,0);glVertex2f(12,12);glTexCoord2f(1,0);glVertex2f(float(12+tw),12);glTexCoord2f(1,1);glVertex2f(float(12+tw),float(12+th));glTexCoord2f(0,1);glVertex2f(12,float(12+th));glEnd();glDisable(GL_TEXTURE_2D);
    }
    void toggle(){visible=!visible;refresh=0;lastStep=renderState.stepNumber;lastFrames=total;}
    void details(){if(!visible)return;mode=mode==OVL_MODE_FULL?OVL_MODE_SIMPLE:OVL_MODE_FULL;refresh=0;}
    void shutdown(){if(texture)glDeleteTextures(1,&texture);glDeleteTextures(3,atlas);ovl_free();}
} integratedOverlay;
