// The Workshop hall. Fixed shelving, benches, walls and floor are cached in one
// display list, rebuilt only when a blast frees some of them. Loose boxes draw as
// taped card, and the visual-only dust, smoke, fire, sparks and card flecks draw
// last as soft camera-facing sprites.
namespace shopArt {GLuint lists[2]{},sign=0,puffTexture=0;uint64_t keys[2]{~0ull,~0ull};}
Color shopColor(int tint){Color c;workshop::unpack(tint,c.r,c.g,c.b);return c;}
bool shopFixed(const Box& b){return !b.dynamic && b.demo==workshop::Station && (b.kind==shooter::BodyKind::Workshop || b.kind==shooter::BodyKind::ShelfPart);}
void shopVertex(PhVec3 p){glVertex3f(p.x,p.y,p.z);}
// A card box with a strip of packing tape over the top and part way down two sides.
void shopBox(const Box& b,Color c,float scale,bool tape){
    float matrix[16];b.renderPose.getColumnMajor44(matrix);glPushMatrix();glMultMatrixf(matrix);if(scale<1)glScalef(scale,scale,scale);
    boxMesh(b.half,c);
    if(tape){const PhVec3 h=b.half;const bool alongX=h.x>=h.z;const float w=(alongX?h.z:h.x)*.2f,drop=h.y*.45f;
        color({std::min(1.f,c.r*1.1f+.04f),std::min(1.f,c.g*1.08f+.03f),std::min(1.f,c.b*1.0f+.02f)});
        glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(-1,-2);glBegin(GL_QUADS);
        if(alongX){glNormal3f(0,1,0);glVertex3f(-h.x,h.y,-w);glVertex3f(-h.x,h.y,w);glVertex3f(h.x,h.y,w);glVertex3f(h.x,h.y,-w);
            for(float s:{-1.f,1.f}){glNormal3f(s,0,0);glVertex3f(s*h.x,h.y-drop,-w);glVertex3f(s*h.x,h.y,-w);glVertex3f(s*h.x,h.y,w);glVertex3f(s*h.x,h.y-drop,w);}}
        else{glNormal3f(0,1,0);glVertex3f(-w,h.y,-h.z);glVertex3f(w,h.y,-h.z);glVertex3f(w,h.y,h.z);glVertex3f(-w,h.y,h.z);
            for(float s:{-1.f,1.f}){glNormal3f(0,0,s);glVertex3f(-w,h.y-drop,s*h.z);glVertex3f(w,h.y-drop,s*h.z);glVertex3f(w,h.y,s*h.z);glVertex3f(-w,h.y,s*h.z);}}
        glEnd();glDisable(GL_POLYGON_OFFSET_FILL);}
    glPopMatrix();
}
// Loose bodies only: fixed parts come from the cached list. Spent card shrinks away.
void workshopSolid(const Box& b,bool shadow){
    using K=shooter::BodyKind;if(shopFixed(b))return;
    const float scale=b.kind==K::CrateChunk && b.life>0 && b.life<.6f?std::max(.05f,b.life/.6f):1.f;
    shopBox(b,shadow?Color{1,1,1}:shopColor(b.tint),scale,!shadow && b.kind==K::Crate);
}
void workshopFixed(bool shadow,const ViewVolume& view){
    using namespace workshop;const float r=(halfRoom+wallThick)*scale;
    if(viewCulling && !view.box({originX-r,-1,originZ-r},{originX+r,wallHeight*scale+1,originZ+r}))return;
    unsigned fixed=0;for(const auto& b:renderState.boxes)fixed+=shopFixed(b);if(!fixed)return;
    // Same scene and the same number still fixed: nothing has moved.
    const uint64_t key=(renderState.revision>>32<<32)|fixed;GLuint& list=shopArt::lists[shadow?1:0];
    if(list && shopArt::keys[shadow?1:0]==key){glCallList(list);return;}
    if(list)glDeleteLists(list,1);list=glGenLists(1);require(list!=0,"Cannot cache the Workshop.");shopArt::keys[shadow?1:0]=key;
    glNewList(list,GL_COMPILE_AND_EXECUTE);glTexCoord3f(0,0,0);glDisable(GL_TEXTURE_2D);
    for(const auto& b:renderState.boxes)if(shopFixed(b))cube(b,shadow?Color{1,1,1}:shopColor(b.tint));
    // Yellow floor lines along each shelving row.
    if(!shadow)for(float z:{-8.2f,-4.8f,-1.4f,2.f,5.4f})for(float side:{-1.f,1.f})decoration(world(0,.004f,z+side*.62f),{9.75f*scale,.006f,.035f*scale},{.86f,.70f,.12f});
    glEndList();
}
// The hall's name board: it floats where the old west wall stood, facing the bridge.
void workshopSign(){
    if(shopArt::sign){glCallList(shopArt::sign);return;}ensureDemoFont();shopArt::sign=glGenLists(1);require(shopArt::sign!=0,"Cannot cache the Workshop sign.");
    glNewList(shopArt::sign,GL_COMPILE_AND_EXECUTE);glTexCoord3f(0,0,0);
    const float x=workshop::westOuter()-.03f,z=workshop::bridgeZ;const char* title="WORKSHOP";const char* hint="BLAST THE SHELVES";
    decoration({x+.01f,7.35f,z},{.02f,.95f,demoTextWidth(title,.8f)*.5f+.6f},{.10f,.14f,.17f});
    demoText({x-.02f,7.85f,z-demoTextWidth(title,.8f)*.5f},title,.8f,{.95f,.78f,.30f},-90);
    demoText({x-.02f,6.85f,z-demoTextWidth(hint,.3f)*.5f},hint,.3f,{.83f,.95f,.98f},-90);
    glEndList();
}
// A soft, lumpy round sprite: brightest in the middle, ragged at the edge.
void ensurePuffTexture(){
    if(shopArt::puffTexture)return;constexpr int n=64;std::vector<unsigned char> pixels(size_t(n*n*4));
    auto lump=[](float x,float y){return .5f+.25f*sinf(x*7.1f+y*2.3f)*cosf(y*5.7f-x*1.9f)+.25f*sinf(x*13.3f-y*11.1f)*.6f;};
    for(int y=0;y<n;++y)for(int x=0;x<n;++x){float u=(x+.5f)/n*2-1,v=(y+.5f)/n*2-1,d=sqrtf(u*u+v*v);
        float edge=std::clamp(1.f-d,0.f,1.f),alpha=edge*edge*(3-2*edge)*(.7f+.3f*lump(u,v));unsigned char* p=&pixels[size_t((y*n+x)*4)];
        p[0]=p[1]=p[2]=255;p[3]=(unsigned char)(255*std::clamp(alpha,0.f,1.f));}
    glGenTextures(1,&shopArt::puffTexture);glBindTexture(GL_TEXTURE_2D,shopArt::puffTexture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,n,n,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
}
void workshopEffects(PhVec3 right,PhVec3 up){
    using namespace workshop;const auto& puffs=renderState.shopPuffs;if(puffs.empty())return;ensurePuffTexture();
    glDisable(GL_LIGHTING);glDisable(GL_CULL_FACE);glDisable(GL_ALPHA_TEST);glEnable(GL_BLEND);glDepthMask(GL_FALSE);
    glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,shopArt::puffTexture);
    auto sprite=[&](const Puff& p,float size){const float c=cosf(p.angle),s=sinf(p.angle);const PhVec3 r=(right*c+up*s)*size,u=(up*c-right*s)*size;
        glTexCoord2f(0,0);shopVertex(p.position-r-u);glTexCoord2f(1,0);shopVertex(p.position+r-u);glTexCoord2f(1,1);shopVertex(p.position+r+u);glTexCoord2f(0,1);shopVertex(p.position-r+u);};
    // Dust and smoke: ordinary blending, fading in quickly and out slowly.
    glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glBegin(GL_QUADS);
    for(const auto& p:puffs)if(p.kind==Dust || p.kind==Smoke){const float t=p.age/p.life;
        glColor4f(p.r,p.g,p.b,p.a*std::min(1.f,p.age/.12f)*powf(1-t,1.3f));sprite(p,p.size);}
    glEnd();
    // Card flecks: small flat bits that flash light and dark as they tumble.
    glDisable(GL_TEXTURE_2D);glBegin(GL_QUADS);
    for(const auto& p:puffs)if(p.kind==Fleck){const float fade=std::clamp((p.life-p.age)/.8f,0.f,1.f),shade=.55f+.45f*fabsf(sinf(p.angle)),squash=.35f+.65f*fabsf(cosf(p.angle*1.3f));
        glColor4f(p.r*shade,p.g*shade,p.b*shade,fade);const PhVec3 r=right*p.size,u=up*(p.size*squash);
        shopVertex(p.position-r-u);shopVertex(p.position+r-u);shopVertex(p.position+r+u);shopVertex(p.position-r+u);}
    glEnd();
    // Fire and the flash add light; the fire cools from yellow to deep red.
    glEnable(GL_TEXTURE_2D);glBlendFunc(GL_SRC_ALPHA,GL_ONE);glBegin(GL_QUADS);
    for(const auto& p:puffs)if(p.kind==Fire || p.kind==Flash){const float t=p.age/p.life;
        if(p.kind==Flash)glColor4f(p.r,p.g,p.b,p.a*(1-t)*(1-t));else glColor4f(p.r,p.g*(1-t*.55f),p.b*(1-t),p.a*powf(1-t,1.4f));sprite(p,p.size);}
    glEnd();
    // Sparks: short hot streaks along their motion.
    glDisable(GL_TEXTURE_2D);glLineWidth(2);glBegin(GL_LINES);
    for(const auto& p:puffs)if(p.kind==Spark && !p.resting){const float t=p.age/p.life;glColor4f(p.r,p.g*(1-t*.45f),p.b*(1-t),1-t);
        shopVertex(p.position);shopVertex(p.position-p.velocity*.03f);}
    glEnd();glLineWidth(1);
    glDepthMask(GL_TRUE);glDisable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glEnable(GL_LIGHTING);glColor4f(1,1,1,1);
}
