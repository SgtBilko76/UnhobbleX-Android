// Cached low-poly valley: faceted terraces, rocks and trees drawn from the same
// tables as the collision. The fall itself is only the real simulated water.
namespace valleyArt {
inline float noise(float x,float y,float z){float v=sinf(x*12.9898f+y*78.233f+z*37.719f)*43758.5453f;return v-floorf(v);}
inline Color shade(Color c,float amount){return {c.r*amount,c.g*amount,c.b*amount};}
inline void triangle(PhVec3 a,PhVec3 b,PhVec3 c,Color tint){
    PhVec3 n=(b-a).cross(c-a);if(n.magnitudeSquared()<1e-10f)return;n.normalize();color(tint);glNormal3fv(&n.x);glVertex3fv(&a.x);glVertex3fv(&b.x);glVertex3fv(&c.x);
}
const Color grass{.34f,.52f,.23f},grassDark{.27f,.44f,.20f},rock{.56f,.57f,.56f},rockDark{.42f,.43f,.45f},wet{.27f,.32f,.37f},pool{.09f,.34f,.55f},stone{.50f,.51f,.50f},wood{.50f,.33f,.18f},woodDark{.36f,.23f,.13f},trunk{.42f,.27f,.15f};
// A flat top broken into shaded triangles; collision stays exactly flat.
void top(float x0,float x1,float z0,float z1,float y,Color base,float step){
    int nx=std::max(1,int((x1-x0)/step+.5f)),nz=std::max(1,int((z1-z0)/step+.5f));float dx=(x1-x0)/float(nx),dz=(z1-z0)/float(nz);
    for(int i=0;i<nx;++i)for(int j=0;j<nz;++j){float x=x0+dx*float(i),z=z0+dz*float(j);PhVec3 a(x,y,z),b(x,y,z+dz),c(x+dx,y,z+dz),d(x+dx,y,z);
        triangle(a,b,c,shade(base,.90f+.20f*noise(x,y,z)));triangle(a,c,d,shade(base,.90f+.20f*noise(z,x,y)));}
}
// One rough side of a block. Corners shared with a neighbour land on the same
// noise, so faces stay closed; only the visual surface moves.
void side(PhVec3 origin,PhVec3 across,PhVec3 up,PhVec3 out,Color a,Color b,float rough,float green){
    float width=across.magnitude(),height=up.magnitude();if(width<.01f || height<.01f)return;
    int nx=std::max(1,int(width/2.2f+.5f)),ny=std::max(1,int(height/1.7f+.5f));
    auto at=[&](int i,int j){PhVec3 p=origin+across*(float(i)/float(nx))+up*(float(j)/float(ny));float n=noise(p.x,p.y,p.z);
        float edge=(i==0 || i==nx || j==ny)?0.f:1.f;return p+out*(rough*n*edge)+PhVec3(0,(n-.5f)*rough*.8f*edge,0);};
    for(int i=0;i<nx;++i)for(int j=0;j<ny;++j){PhVec3 p=at(i,j),q=at(i+1,j),r=at(i+1,j+1),s=at(i,j+1);
        bool lip=green>0 && j==ny-1;float v=noise(p.x,p.z,p.y),w=noise(p.z,p.y,p.x);Color c=lip?grassDark:(j%2?a:b);
        triangle(p,q,r,shade(c,.86f+.28f*v));triangle(p,r,s,shade(c,.86f+.28f*w));}
}
void block(const waterfall::Solid& s){
    using L=waterfall::Look;
    if(s.look==L::Wood){color(wood);PhVec3 h=waterfall::half(s),m=waterfall::middle(s);
        glEnd();
        if(h.z>1.f)for(float z=s.z0+.28f;z<s.z1;z+=.6f)decoration({m.x,m.y+.03f,z},{h.x+.14f,h.y,.27f},noise(z,1,2)>.5f?wood:woodDark);
        else if(h.y>.4f && h.x>1.f){for(float y:{s.y1-.06f,s.y0+.5f})decoration({m.x,y,m.z},{h.x,.05f,h.z},wood);for(float x:{s.x0+.1f,m.x,s.x1-.1f})decoration({x,m.y,m.z},{.07f,h.y,h.z},woodDark);}
        else decoration(m,h,woodDark);
        glBegin(GL_TRIANGLES);return;}
    Color tone=s.look==L::Grass?grass:s.look==L::Pool?pool:s.look==L::Wet?wet:s.look==L::Stone?stone:rock;
    Color a=s.look==L::Wet?wet:rock,b=s.look==L::Wet?shade(wet,.86f):rockDark;
    float rough=s.look==L::Stone?.06f:s.look==L::Wet || s.look==L::Pool?.04f:.30f,lip=s.look==L::Grass?1.f:0.f;
    top(s.x0,s.x1,s.z0,s.z1,s.y1,tone,s.look==L::Grass?3.f:s.look==L::Pool?1.6f:2.f);
    float height=s.y1-s.y0;
    side({s.x1,s.y0,s.z1},{s.x0-s.x1,0,0},{0,height,0},{0,0,1},a,b,rough,lip);
    side({s.x0,s.y0,s.z0},{s.x1-s.x0,0,0},{0,height,0},{0,0,-1},a,b,rough,lip);
    side({s.x0,s.y0,s.z1},{0,0,s.z0-s.z1},{0,height,0},{-1,0,0},a,b,rough,lip);
    side({s.x1,s.y0,s.z0},{0,0,s.z1-s.z0},{0,height,0},{1,0,0},a,b,rough,lip);
}
void plate(const waterfall::Plate& p){
    float c=cosf(p.angle),s=-sinf(p.angle),run=p.half.z*c,rise=p.half.z*s;int n=int(p.half.z);bool ramp=p.look==waterfall::Look::Grass;
    for(int i=0;i<n;++i){float t0=float(i)/float(n),t1=float(i+1)/float(n);
        auto at=[&](float t,float x){return PhVec3(p.surface.x+x,p.surface.y-rise+2*rise*t+.012f,p.surface.z-run+2*run*t);};
        for(int j=0;j<2;++j){float x0=-p.half.x+p.half.x*float(j),x1=x0+p.half.x;Color tone=ramp?grass:wet;
            triangle(at(t0,x0),at(t1,x0),at(t1,x1),shade(tone,.9f+.2f*noise(t0,x0,1)));triangle(at(t0,x0),at(t1,x1),at(t0,x1),shade(tone,.9f+.2f*noise(x0,t0,2)));}
        if(ramp)for(float x:{-p.half.x,p.half.x}){PhVec3 a=at(t0,x),b=at(t1,x),a0(a.x,0,a.z),b0(b.x,0,b.z);float flip=x>0?1.f:-1.f;Color tone=shade(i%2?rock:rockDark,.9f+.2f*noise(a.z,1,1));
            if(flip>0){triangle(a0,b0,b,tone);triangle(a0,b,a,tone);}else{triangle(b0,a0,a,tone);triangle(b0,a,b,tone);}}}
}
// A squashed, dented icosahedron with one shade per facet.
void boulder(PhVec3 c,float r,float squash,Color base){
    const float t=1.618034f;const PhVec3 raw[12]={{-1,t,0},{1,t,0},{-1,-t,0},{1,-t,0},{0,-1,t},{0,1,t},{0,-1,-t},{0,1,-t},{t,0,-1},{t,0,1},{-t,0,-1},{-t,0,1}};
    static const int faces[20][3]={{0,11,5},{0,5,1},{0,1,7},{0,7,10},{0,10,11},{1,5,9},{5,11,4},{11,10,2},{10,7,6},{7,1,8},{3,9,4},{3,4,2},{3,2,6},{3,6,8},{3,8,9},{4,9,5},{2,4,11},{6,2,10},{8,6,7},{9,8,1}};
    PhVec3 v[12];for(int i=0;i<12;++i){PhVec3 d=raw[i];d.normalize();float dent=.74f+.42f*noise(c.x+float(i),c.y,c.z);v[i]=c+PhVec3(d.x*r*dent,d.y*r*dent*squash,d.z*r*dent);}
    for(const auto& f:faces)triangle(v[f[0]],v[f[1]],v[f[2]],shade(base,.82f+.34f*noise(float(f[0]),c.x,float(f[2]))));
}
void cone(PhVec3 base,float radius,float height,Color tint,float seed){
    const int sides=7;for(int i=0;i<sides;++i){float a=seed+float(i)*6.2831853f/sides,b=seed+float(i+1)*6.2831853f/sides;PhVec3 p(base.x+sinf(a)*radius,base.y,base.z+cosf(a)*radius),q(base.x+sinf(b)*radius,base.y,base.z+cosf(b)*radius),tip=base+PhVec3(0,height,0);
        triangle(p,q,tip,shade(tint,.84f+.3f*noise(float(i),seed,1)));triangle(q,p,base,shade(tint,.62f));}
}
void tree(const waterfall::Tree& t){
    PhVec3 foot(t.x,t.y,t.z);float seed=t.x*.37f+t.z*.21f,trunkTop=t.height*(t.round?.48f:.30f);
    cone(foot,.30f,trunkTop*1.25f,trunk,seed);
    if(t.round){for(int i=0;i<3;++i){float a=seed+float(i)*2.1f,r=t.height*.13f;boulder(foot+PhVec3(sinf(a)*r,t.height*(.64f+.07f*float(i)),cosf(a)*r),t.height*(.30f-.03f*float(i)),.86f,i==1?grassDark:Color{.36f,.62f,.21f});}return;}
    Color greens[3]={{.15f,.40f,.27f},{.18f,.46f,.28f},{.22f,.52f,.30f}};
    for(int i=0;i<3;++i){float f=float(i)/3.f;cone(foot+PhVec3(0,trunkTop+t.height*.70f*f*.72f,0),t.height*(.30f-.075f*float(i)),t.height*.42f,greens[i],seed+float(i));}
}
}
void waterfallFixtures(){
    static GLuint list=0;if(list){glCallList(list);return;}list=glGenLists(1);require(list!=0,"Cannot cache the waterfall valley.");glNewList(list,GL_COMPILE_AND_EXECUTE);
    glDisable(GL_TEXTURE_2D);glTexCoord3f(0,0,0);glBegin(GL_TRIANGLES);
    for(const auto& s:waterfall::solids())valleyArt::block(s);
    for(int i=0;i<2;++i)valleyArt::plate(waterfall::plates()[i]);
    for(const auto& r:waterfall::boulders())valleyArt::boulder({r.x,r.y+r.radius*.42f,r.z},r.radius,.72f,r.y<0 || (r.y>6 && r.y<8.5f)?valleyArt::rockDark:valleyArt::rock);
    for(const auto& t:waterfall::trees())valleyArt::tree(t);
    glEnd();
    // The cave mouth that swallows the stream and the dark hollow of the spring.
    decoration({67.98f,.75f,108},{.04f,.75f,1.35f},{.035f,.04f,.05f});decoration({48,10.15f,waterfall::z1-.02f},{1.5f,1.1f,.04f},{.035f,.04f,.05f});
    glEndList();
}
void waterfallSign(){
    static GLuint list=0;if(list){glCallList(list);return;}ensureDemoFont();list=glGenLists(1);require(list!=0,"Cannot cache the valley sign.");glNewList(list,GL_COMPILE_AND_EXECUTE);
    const Color frame{.36f,.23f,.13f};const float x=waterfall::bridgeX,h=waterfall::bridgeHalf,z=waterfall::islandRail;
    for(float side:{-1.f,1.f})decoration({x+side*(h+.2f),2.6f,z},{.2f,2.6f,.2f},frame);
    decoration({x,5.3f,z},{h+.6f,.55f,.16f},{.10f,.14f,.17f});
    const char* title="WATERFALL";demoText({x+demoTextWidth(title,.62f)*.5f,5.75f,z-.2f},title,.62f,{.83f,.95f,.98f},180);
    glEndList();
}
