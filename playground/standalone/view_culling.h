// Render-only culling against whatever camera is current, so the main view and
// the shadow map share one test. Nothing here reaches the simulation.
bool viewCulling=true;
struct ViewVolume {
    float planes[6][4];
    void capture(){
        float p[16],m[16],c[16];glGetFloatv(GL_PROJECTION_MATRIX,p);glGetFloatv(GL_MODELVIEW_MATRIX,m);
        for(int col=0;col<4;++col)for(int row=0;row<4;++row){c[col*4+row]=0;for(int k=0;k<4;++k)c[col*4+row]+=p[k*4+row]*m[col*4+k];}
        for(int axis=0;axis<3;++axis)for(int sign=0;sign<2;++sign){float* plane=planes[axis*2+sign];float flip=sign?-1.f:1.f;
            for(int col=0;col<4;++col)plane[col]=c[col*4+3]+flip*c[col*4+axis];
            float length=sqrtf(plane[0]*plane[0]+plane[1]*plane[1]+plane[2]*plane[2]);if(length>1e-6f)for(int col=0;col<4;++col)plane[col]/=length;}
    }
    bool sphere(PhVec3 c,float radius)const{
        for(const auto& p:planes)if(p[0]*c.x+p[1]*c.y+p[2]*c.z+p[3]<-radius)return false;
        return true;
    }
    bool box(PhVec3 low,PhVec3 high)const{
        for(const auto& p:planes)if(p[0]*(p[0]>0?high.x:low.x)+p[1]*(p[1]>0?high.y:low.y)+p[2]*(p[2]>0?high.z:low.z)+p[3]<0)return false;
        return true;
    }
    // Water reaches past its particle centres through the surface blur.
    template<class ParticleType> bool anyWater(const ParticleType* particles,unsigned count)const{
        for(unsigned i=0;i<count;++i)if(sphere(particles[i].position,2.f))return true;
        return false;
    }
};
