// Purpose-built first-person low-poly water pistol and gripping hand/arm.
// All geometry is in camera space, with the nozzle facing negative Z.
struct WeaponMesh {
    struct Vertex {PhVec3 position,normal,color;};
    // Octagonal cross-section: the chunky bevels of a toy shell and a faceted limb.
    struct Ring {PhVec3 p[8];};
    std::vector<Vertex> triangles;GLuint displayList=0,linearList=0;unsigned sourceVertices=0;
    static constexpr float yaw=42.f,scale=.70f;
    PhVec3 mount{.52f,-.22f,-1.40f},muzzle{0,0,0};
    void triangle(PhVec3 a,PhVec3 b,PhVec3 c,PhVec3 tint){
        PhVec3 n=(b-a).cross(c-a);if(n.magnitudeSquared()<1e-10f)return;n.normalize();
        triangles.push_back({a,n,tint});triangles.push_back({b,n,tint});triangles.push_back({c,n,tint});
    }
    void quad(PhVec3 a,PhVec3 b,PhVec3 c,PhVec3 d,PhVec3 tint){triangle(a,b,c,tint);triangle(a,c,d,tint);}
    // Ring in the plane spanned by right/up at center; counter-clockwise seen from +forward.
    static Ring ring(PhVec3 center,PhVec3 right,PhVec3 up,float hx,float hy,float bevel){
        float b=std::min(bevel,std::min(hx,hy)*.8f);Ring r;
        const float x[8]={-hx+b,hx-b,hx,hx,hx-b,-hx+b,-hx,-hx},y[8]={-hy,-hy,-hy+b,hy-b,hy,hy,hy-b,-hy+b};
        for(int i=0;i<8;++i)r.p[i]=center+right*x[i]+up*y[i];
        return r;
    }
    void bridge(const Ring& a,const Ring& b,PhVec3 tint){for(int i=0;i<8;++i){int j=(i+1)%8;quad(a.p[i],a.p[j],b.p[j],b.p[i],tint);}}
    void cap(const Ring& r,bool front,PhVec3 tint){
        for(int i=1;i<7;++i){if(front)triangle(r.p[0],r.p[i],r.p[i+1],tint);else triangle(r.p[0],r.p[i+1],r.p[i],tint);}
    }
    // Axis-aligned run along Z: each ring is {z,centre x,centre y,half x,half y,bevel}.
    struct Section {float z,x,y,hx,hy,bevel;};
    void loft(std::initializer_list<Section> sections,PhVec3 tint){
        Ring previous;bool first=true;
        for(const auto& s:sections){Ring r=ring({s.x,s.y,s.z},{1,0,0},{0,1,0},s.hx,s.hy,s.bevel);
            if(first){cap(r,false,tint);first=false;}else bridge(previous,r,tint);previous=r;}
        cap(previous,true,tint);
    }
    void shell(PhVec3 center,float hx,float hy,float z0,float z1,float bevel,PhVec3 tint){
        loft({{z0,center.x,center.y,hx,hy,bevel},{z1,center.x,center.y,hx,hy,bevel}},tint);
    }
    // Oriented tapered prism from a to b. `side` hints which way the section's up axis faces.
    void limb(PhVec3 a,PhVec3 b,PhVec3 side,float hx0,float hy0,float hx1,float hy1,float bevel,PhVec3 tint){
        PhVec3 f=b-a;if(f.magnitudeSquared()<1e-8f)return;f.normalize();
        PhVec3 u=side-f*side.dot(f);if(u.magnitudeSquared()<1e-8f)return;u.normalize();PhVec3 r=u.cross(f);
        Ring r0=ring(a,r,u,hx0,hy0,bevel),r1=ring(b,r,u,hx1,hy1,bevel);cap(r0,false,tint);bridge(r0,r1,tint);cap(r1,true,tint);
    }
    // Eight-sided cylinder along Z; the faceted barrel pieces of the nozzle.
    void barrel(float radius,float z0,float z1,PhVec3 tint){
        loft({{z0,0,.03f,radius,radius,radius*.42f},{z1,0,.03f,radius,radius,radius*.42f}},tint);
    }
    // Four fingers wrap the front of the grip and end on its left face.
    void finger(PhVec3 grip,PhVec3 tint,PhVec3 tipTint){
        const float t=.05f;
        PhVec3 palmSide=grip+PhVec3(.13f,0,-.145f),knuckle=grip+PhVec3(-.157f,0,-.145f),tip=grip+PhVec3(-.158f,-.004f,.045f);
        limb(palmSide,knuckle,{0,1,0},t,t,t,t,.016f,tint);
        limb(knuckle+PhVec3(0,0,-.03f),tip,{0,1,0},t,t,t*.88f,t*.9f,.016f,tint);
        limb(knuckle+PhVec3(.0f,0,-.0f),knuckle+PhVec3(-.012f,0,.07f),{0,1,0},t*1.04f,t*1.04f,t*1.02f,t*1.02f,.02f,tipTint);
    }
    void build(){
        if(!triangles.empty())return;
        const PhVec3 white(.76f,.79f,.81f),light(.89f,.91f,.92f),edge(.53f,.57f,.59f),dark(.17f,.20f,.22f),blue(.025f,.39f,.90f),blueLight(.04f,.53f,1.f),orange(1.f,.34f,.035f),orangeDark(.68f,.18f,.02f),
            skin(.80f,.82f,.84f),skinLight(.91f,.92f,.93f),band(.20f,.23f,.26f);
        // Body: chunky white shell with a rear cap.
        loft({{-.56f,0,0,.215f,.15f,.07f},{-.46f,0,0,.265f,.18f,.07f},{.36f,0,0,.265f,.18f,.07f},{.42f,0,.01f,.20f,.14f,.05f}},white);
        // Blue reservoir: octagonal, sloping toward the nozzle and chamfered at the back.
        loft({{-.50f,0,.17f,.15f,.05f,.04f},{-.34f,0,.255f,.235f,.15f,.085f},{.27f,0,.255f,.245f,.16f,.085f},{.38f,0,.215f,.205f,.12f,.07f}},blue);
        loft({{-.33f,0,.395f,.16f,.02f,.012f},{.24f,0,.405f,.17f,.022f,.012f}},blueLight);
        // Small grey nub on the front slope.
        loft({{-.40f,0,.355f,.055f,.032f,.012f},{-.28f,0,.37f,.055f,.032f,.012f}},edge);
        // Nozzle: dark collar, big faceted orange ring, inner step and bore.
        shell({0,.015f,0},.225f,.185f,-.68f,-.54f,.06f,dark);
        barrel(.205f,-.92f,-.66f,orange);barrel(.15f,-.975f,-.91f,orangeDark);barrel(.09f,-.985f,-.973f,dark);
        // Rear edge cap.
        shell({0,.03f,0},.20f,.10f,.40f,.46f,.025f,edge);shell({0,.035f,0},.145f,.075f,.455f,.50f,.02f,orange);
        // Orange side sliders on both sides of the body.
        shell({-.282f,-.01f,0},.03f,.058f,-.02f,.30f,.014f,orange);shell({.282f,-.01f,0},.03f,.058f,-.02f,.30f,.014f,orange);
        // Raked dark grip with an orange foot, trigger guard and trigger.
        limb({0,-.16f,.215f},{0,-.66f,.33f},{0,.2f,1},.115f,.105f,.12f,.105f,.04f,dark);
        limb({0,-.66f,.33f},{0,-.73f,.346f},{0,.2f,1},.13f,.12f,.13f,.12f,.03f,orangeDark);
        limb({0,-.225f,-.255f},{0,-.225f,.125f},{0,0,1},.085f,.022f,.085f,.022f,.012f,edge);
        limb({0,-.18f,-.265f},{0,-.235f,-.245f},{0,0,1},.085f,.03f,.085f,.03f,.012f,edge);
        limb({0,-.165f,-.075f},{0,-.295f,-.105f},{0,0,1},.034f,.03f,.03f,.03f,.012f,orange);
        // Hand: four wrapped fingers, thumb on the body, back of hand, wrist band and forearm.
        for(int i=0;i<4;++i){float y=-.235f-float(i)*.105f;PhVec3 grip(0,y,.215f+(-.16f-y)*.23f);finger(grip,i%2?skin:skinLight,i%2?skinLight:skin);}
        limb({.12f,-.18f,.30f},{.20f,-.44f,.58f},{0,0,1},.14f,.10f,.14f,.115f,.045f,skin);
        limb({.19f,-.40f,.52f},{.26f,-.54f,.74f},{0,0,1},.13f,.115f,.125f,.12f,.04f,skinLight);
        limb({.25f,-.52f,.70f},{.275f,-.565f,.79f},{0,0,1},.15f,.14f,.15f,.14f,.03f,band);
        limb({.27f,-.56f,.78f},{.62f,-1.1f,1.7f},{0,0,1},.15f,.14f,.25f,.21f,.06f,skin);
        sourceVertices=unsigned(triangles.size());PhMat33 rotation;rotation.rotY(yaw*3.14159265f/180.f);muzzle=mount+rotation*(PhVec3(0,.03f,-.985f)*scale);
        if(logFile)fprintf(logFile,"Low-poly water pistol: %u triangles; view muzzle %.3f %.3f %.3f.\n",unsigned(triangles.size()/3),muzzle.x,muzzle.y,muzzle.z);
    }
    // The palette is authored as display colours. While fluid is on screen the post pass
    // reads the scene as linear light, so that list is compiled with decoded colours.
    void compile(GLuint& list,bool linear){
        list=glGenLists(1);require(list!=0,"Cannot cache water pistol geometry.");glNewList(list,GL_COMPILE);glBegin(GL_TRIANGLES);
        for(const auto& v:triangles){PhVec3 c=v.color;if(linear)c=PhVec3(powf(c.x,2.2f),powf(c.y,2.2f),powf(c.z,2.2f));
            glColor3fv(&c.x);glNormal3fv(&v.normal.x);glVertex3fv(&v.position.x);}
        glEnd();glEndList();
    }
    void draw(bool linear=false){
        require(!triangles.empty(),"Water pistol model was not built.");
        GLuint& list=linear?linearList:displayList;if(!list)compile(list,linear);
        glPushMatrix();glTranslatef(mount.x,mount.y,mount.z);glRotatef(yaw,0,1,0);glScalef(scale,scale,scale);glCallList(list);glPopMatrix();
    }
    void shutdown(){if(displayList)glDeleteLists(displayList,1);if(linearList)glDeleteLists(linearList,1);displayList=linearList=0;}
};
