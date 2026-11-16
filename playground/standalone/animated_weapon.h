#pragma once

// Prebaked camera-space object transforms preserve Blender's bone parenting
// without coupling the rendering rate to the physics simulation.
struct AnimatedWeapon {
    struct Matrix {float v[16]{};};
    struct Part {std::string name;std::vector<WeaponMesh::Vertex> vertices;Matrix base;GLuint list[2]{};};
    struct Clip {unsigned frames=0;std::vector<Matrix> poses;};
    std::vector<Part> parts;std::array<Clip,5> clips;unsigned sampleHz=60,muzzlePart=0,clipCount=0;PhVec3 muzzleLocal{0,0,0};
    bool available=false,attempted=false;
    static Matrix multiply(const Matrix& a,const Matrix& b){Matrix out;
        for(int c=0;c<4;++c)for(int r=0;r<4;++r)for(int k=0;k<4;++k)out.v[c*4+r]+=a.v[k*4+r]*b.v[c*4+k];return out;}
    static PhVec3 point(const Matrix& m,PhVec3 p){return {m.v[0]*p.x+m.v[4]*p.y+m.v[8]*p.z+m.v[12],m.v[1]*p.x+m.v[5]*p.y+m.v[9]*p.z+m.v[13],m.v[2]*p.x+m.v[6]*p.y+m.v[10]*p.z+m.v[14]};}
    bool load(const char* path){
        if(attempted)return available;attempted=true;FILE* f=fopen(path,"rb");if(!f)return false;
        auto read=[&](void* p,size_t bytes){return fread(p,1,bytes,f)==bytes;};
        char magic[4];unsigned count=0,actions=0,hz=0;bool ok=read(magic,4) && !memcmp(magic,"UXW1",4) && read(&count,4) && read(&actions,4) && read(&hz,4);
        ok=ok && count>0 && count<=128 && (actions==4 || actions==5) && hz==60;
        if(ok){parts.resize(count);sampleHz=hz;clipCount=actions;}
        for(unsigned i=0;ok && i<count;++i){unsigned len=0,n=0;ok=read(&len,4) && len>0 && len<=128;if(!ok)break;
            parts[i].name.resize(len);ok=read(&parts[i].name[0],len) && read(&n,4) && n>0 && n<=100000 && n%3==0;if(!ok)break;
            parts[i].vertices.resize(n);for(auto& v:parts[i].vertices)if(!(ok=read(&v.position.x,12) && read(&v.normal.x,12) && read(&v.color.x,12)))break;
            if(ok)ok=read(parts[i].base.v,sizeof(Matrix));}
        if(ok)ok=read(&muzzlePart,4) && read(&muzzleLocal.x,12) && muzzlePart<count;
        for(unsigned c=0;ok && c<actions;++c){unsigned n=0;ok=read(&n,4) && n>=2 && n<=2000;if(!ok)break;
            clips[c].frames=n;clips[c].poses.resize(size_t(n)*count);ok=read(clips[c].poses.data(),clips[c].poses.size()*sizeof(Matrix));}
        if(ok)ok=fgetc(f)==EOF;fclose(f);
        if(!ok){parts.clear();for(auto& c:clips)c=Clip{};return false;}
        available=true;if(logFile){fprintf(logFile,"Blender weapon rig loaded: %u parts, %u 60 Hz action clips.\n",count,actions);fflush(logFile);}return true;
    }
    Matrix sample(unsigned clip,unsigned part,float seconds)const{
        const Clip& c=clips[clip];float t=std::clamp(seconds*float(sampleHz),0.f,float(c.frames-1));unsigned a=unsigned(t),b=std::min(a+1,c.frames-1);float f=t-float(a);Matrix result;
        const Matrix& x=c.poses[size_t(a)*parts.size()+part];const Matrix& y=c.poses[size_t(b)*parts.size()+part];
        for(int i=0;i<16;++i)result.v[i]=x.v[i]+(y.v[i]-x.v[i])*f;return result;
    }
    static Matrix weighted(const Matrix& delta,float weight){Matrix result;
        for(int i=0;i<16;++i){float identity=i%5==0?1.f:0.f;result.v[i]=identity+(delta.v[i]-identity)*weight;}return result;}
    Matrix inspectPose(unsigned part,const WeaponAnimation& animation)const{
        Matrix result=animation.inspect>=0?sample(unsigned(animation.inspect+1),part,animation.inspectTime):parts[part].base;
        if(animation.inspect>=0 && animation.inspectTime>199.f/30.f-.35f){float t=std::clamp((animation.inspectTime-(199.f/30.f-.35f))/.35f,0.f,1.f);
            for(int i=0;i<16;++i)result.v[i]+=(parts[part].base.v[i]-result.v[i])*t;}
        if(animation.inspectBlend<1 && part<animation.inspectFrom.size()){float t=animation.inspectBlend;t=t*t*(3-2*t);
            for(int i=0;i<16;++i)result.v[i]=animation.inspectFrom[part][i]+(result.v[i]-animation.inspectFrom[part][i])*t;}
        return result;
    }
    Matrix motionPose(unsigned part,const WeaponAnimation& animation)const{
        if(animation.alternate==WeaponAnimation::AltOff || clipCount<5)return inspectPose(part,animation);
        Matrix result=sample(4,part,(animation.alternateFrame-1.f)/30.f);
        if(animation.alternate==WeaponAnimation::AltExit && animation.alternateFrame>138.f){float t=std::clamp((animation.alternateFrame-138.f)/5.f,0.f,1.f);
            for(int i=0;i<16;++i)result.v[i]+=(parts[part].base.v[i]-result.v[i])*t;}
        if(animation.alternateBlend<1 && part<animation.alternateFrom.size()){float t=animation.alternateBlend;t=t*t*(3-2*t);
            for(int i=0;i<16;++i)result.v[i]=animation.alternateFrom[part][i]+(result.v[i]-animation.alternateFrom[part][i])*t;}
        return result;
    }
    std::vector<std::array<float,16>> captureMotion(const WeaponAnimation& animation)const{
        std::vector<std::array<float,16>> result(parts.size());for(unsigned i=0;i<parts.size();++i){Matrix m=motionPose(i,animation);std::copy(m.v,m.v+16,result[i].begin());}return result;
    }
    void beginAlternate(WeaponAnimation& animation)const{
        if(clipCount<5)return;auto previous=captureMotion(animation);animation.inspect=-1;animation.inspectTime=-1;animation.inspectFrom.clear();animation.inspectBlend=1;
        animation.alternate=WeaponAnimation::AltEnter;animation.alternateFrame=1;animation.alternateFrom=std::move(previous);animation.alternateBlend=0;
    }
    void endAlternate(WeaponAnimation& animation)const{
        if(animation.alternate==WeaponAnimation::AltOff || animation.alternate==WeaponAnimation::AltExit)return;auto previous=captureMotion(animation);
        animation.alternate=WeaponAnimation::AltExit;animation.alternateFrame=105;animation.alternateFrom=std::move(previous);animation.alternateBlend=0;
    }
    void beginInspect(WeaponAnimation& animation)const{
        auto previous=captureMotion(animation);animation.alternate=WeaponAnimation::AltOff;animation.alternateFrom.clear();animation.alternateBlend=1;
        animation.beginInspect();animation.inspectFrom=std::move(previous);animation.inspectBlend=0;
    }
    void cancelInspect(WeaponAnimation& animation)const{
        std::vector<std::array<float,16>> previous(parts.size());
        for(unsigned i=0;i<parts.size();++i){Matrix m=motionPose(i,animation);std::copy(m.v,m.v+16,previous[i].begin());}
        animation.alternate=WeaponAnimation::AltOff;animation.alternateFrom.clear();animation.alternateBlend=1;animation.inspect=-1;animation.inspectTime=-1;animation.inspectFrom=std::move(previous);animation.inspectBlend=0;
    }
    Matrix pose(unsigned part,const WeaponAnimation& animation)const{
        Matrix result=motionPose(part,animation);
        if(animation.sustainedAmount>0)result=multiply(result,weighted(sample(0,part,.10f),animation.sustainedAmount));
        if(animation.recoilTime>=0)result=multiply(result,weighted(sample(0,part,animation.recoilTime*(14.f/30.f)/animation.recoilDuration),animation.recoilAmount));return result;
    }
    PhVec3 muzzle(const WeaponAnimation& animation)const{return point(pose(muzzlePart,animation),muzzleLocal);}
    PhVec3 muzzleDirection(const WeaponAnimation& animation)const{Matrix m=pose(muzzlePart,animation);PhVec3 d=point(m,muzzleLocal+PhVec3(0,0,-1))-point(m,muzzleLocal);d.normalize();return d;}
    void compile(Part& part,bool linear){GLuint& list=part.list[linear?1:0];list=glGenLists(1);require(list!=0,"Cannot cache animated weapon geometry.");
        bool hand=part.name.find("Finger")==0 || part.name.find("Forearm")==0 || part.name.find("Hand")==0 || part.name.find("Wrist")==0;
        glNewList(list,GL_COMPILE);glBegin(GL_TRIANGLES);for(const auto& v:part.vertices){PhVec3 c=v.color;
            if(hand && c.x>.45f && c.y>.45f && c.z>.45f)c*=.67f;
            else if(!hand && c.x>.6f && c.y>.6f && c.z>.6f)c*=.88f;
            if(linear)c=PhVec3(powf(c.x,2.2f),powf(c.y,2.2f),powf(c.z,2.2f));glColor3fv(&c.x);glNormal3fv(&v.normal.x);glVertex3fv(&v.position.x);}glEnd();glEndList();}
    void draw(const WeaponAnimation& animation,bool linear){for(unsigned i=0;i<parts.size();++i){Part& part=parts[i];GLuint& list=part.list[linear?1:0];if(!list)compile(part,linear);
            Matrix m=pose(i,animation);glPushMatrix();glMultMatrixf(m.v);glCallList(list);glPopMatrix();}}
    void drawVacuum(const WeaponAnimation& animation,bool blow){
        Matrix m=pose(muzzlePart,animation);glPushMatrix();glMultMatrixf(m.v);glTranslatef(muzzleLocal.x,muzzleLocal.y,muzzleLocal.z);
        glDisable(GL_LIGHTING);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);
        constexpr int segments=20;constexpr float pi=3.14159265f;
        glBegin(GL_TRIANGLE_STRIP);for(int i=0;i<=segments;++i){float a=2*pi*i/segments,c=cosf(a),s=sinf(a);
            glColor4f(.30f,.85f,1.f,.12f);glVertex3f(.07f*c,.07f*s,-.05f);
            glColor4f(.35f,.80f,1.f,.025f);glVertex3f(1.05f*c,1.05f*s,-3.5f);}glEnd();
        float phase=float(fmod(animation.clock*1.5,1.0));for(int ring=0;ring<4;++ring){float t=(ring+(blow?phase:1.f-phase))/4.f;float radius=.07f+.98f*t;
            glColor4f(.50f,.90f,1.f,.20f*(1.f-t));glBegin(GL_LINE_LOOP);for(int i=0;i<segments;++i){float a=2*pi*i/segments;glVertex3f(radius*cosf(a),radius*sinf(a),-.05f-3.45f*t);}glEnd();}
        glDepthMask(GL_TRUE);glDisable(GL_BLEND);glPopMatrix();
    }
    void shutdown(){for(auto& part:parts)for(GLuint& list:part.list)if(list){glDeleteLists(list,1);list=0;}}
};
