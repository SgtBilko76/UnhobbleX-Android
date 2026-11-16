#include "glass_render.inl"
GLuint demoFont=0;
GLuint demoFixtureLists[8]{},demoFixtureDepth=0;
void ensureDemoFont(){integratedOverlay.initializeFont();demoFont=integratedOverlay.atlas[2];}
float demoTextWidth(const char* label,float size){
    ensureDemoFont();float pen=0;for(const unsigned char* c=(const unsigned char*)label;*c;++c)pen+=integratedOverlay.glyphs[2][*c>=32 && *c<128?*c-32:'?'-32].advance;return pen*size/26;
}
void demoText(PhVec3 p,const char* label,float size,Color tint,float angle=90){
    ensureDemoFont();glPushMatrix();glTranslatef(p.x,p.y,p.z);glRotatef(angle,0,1,0);glScalef(size/26,size/26,size/26);
    glNormal3f(0,0,1);color(tint);glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,demoFont);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);
    float pen=0;glBegin(GL_QUADS);for(const unsigned char* c=(const unsigned char*)label;*c;++c){const auto& g=integratedOverlay.glyphs[2][*c>=32 && *c<128?*c-32:'?'-32];
        float x=pen+g.x,y=float(-g.y),u=g.u+float(g.w)/512,v=g.v+float(g.h)/288;
        glTexCoord3f(g.u,g.v,2);glVertex3f(x,y,0);glTexCoord3f(g.u,v,2);glVertex3f(x,y-g.h,0);glTexCoord3f(u,v,2);glVertex3f(x+g.w,y-g.h,0);glTexCoord3f(u,g.v,2);glVertex3f(x+g.w,y,0);pen+=g.advance;}
    glEnd();glDepthMask(GL_TRUE);glDisable(GL_BLEND);glDisable(GL_TEXTURE_2D);glTexCoord3f(0,0,0);glPopMatrix();
}
void grassGround(const Box& b,bool shadow){
    cube(b,shadow?Color{1,1,1}:Color{.24f,.32f,.18f});if(shadow)return;
    auto& level=physics.legacy;auto it=std::find(level.textureFiles.begin(),level.textureFiles.end(),"texture3.jpg");
    if(it==level.textureFiles.end())return;size_t index=size_t(it-level.textureFiles.begin());if(index>=level.textures.size())return;
    glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,level.textures[index]);glColor4f(1,1,1,1);float matrix[16];b.renderPose.getColumnMajor44(matrix);glPushMatrix();glMultMatrixf(matrix);
    float y=b.half.y+.005f;glNormal3f(0,1,0);glBegin(GL_QUADS);for(PhVec3 p:{PhVec3(-b.half.x,y,-b.half.z),PhVec3(-b.half.x,y,b.half.z),PhVec3(b.half.x,y,b.half.z),PhVec3(b.half.x,y,-b.half.z)}){
        PhVec3 world=b.renderPose*p;glTexCoord3f((11.04f-world.z)*.125f,(10.74f-world.x)*.125f,1);glVertex3fv(&p.x);}glEnd();glPopMatrix();glDisable(GL_TEXTURE_2D);glTexCoord3f(0,0,0);
}
// The open-floor area: the Rabbit scene's dark teal tiles, cached once.
void openFloor(const Box& b,bool shadow){
    cube(b,shadow?Color{1,1,1}:Color{.055f,.115f,.14f});if(shadow)return;
    static GLuint list=0;float matrix[16];b.renderPose.getColumnMajor44(matrix);glPushMatrix();glMultMatrixf(matrix);
    if(!list){list=glGenLists(1);require(list!=0,"Cannot cache open-floor tiles.");glNewList(list,GL_COMPILE);
        glNormal3f(0,1,0);glColor3f(.10f,.21f,.26f);glBegin(GL_QUADS);float y=b.half.y+.004f;
        for(int i=0;i<int(b.half.x);++i)for(int j=0;j<int(b.half.z);++j){if((i+j)&1)continue;float x=-b.half.x+2.f*float(i),z=-b.half.z+2.f*float(j);
            glVertex3f(x,y,z);glVertex3f(x,y,z+2);glVertex3f(x+2,y,z+2);glVertex3f(x+2,y,z);}
        glEnd();glEndList();}
    glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(-1,-1);glCallList(list);glDisable(GL_POLYGON_OFFSET_FILL);glPopMatrix();
}
#include "workshop_render.inl"
void demoSolid(const Box& b,bool shadow){
    using Kind=shooter::BodyKind;glTexCoord3f(0,0,0);glDisable(GL_TEXTURE_2D);
    if(b.kind==Kind::DemoGlass || b.kind==Kind::GlassRabbit || b.kind==Kind::GlassRabbitShard)return;
    if(b.kind==Kind::HouseGround || (b.kind==Kind::ZeroShell && b.demo>=2 && b.renderPose.t.y<0 && b.half.y<=.5f)){grassGround(b,shadow);return;}
    if(b.kind==Kind::ZeroShell || b.kind==Kind::ZeroCeiling || b.kind==Kind::ZeroProp){
        if(shadow){if(b.kind==Kind::ZeroProp && b.round){float matrix[16];b.renderPose.getColumnMajor44(matrix);glPushMatrix();glMultMatrixf(matrix);orb(b.half.x,{1,1,1});glPopMatrix();}else cube(b,{1,1,1});return;}
        if(b.kind==Kind::ZeroProp){static const Color palette[]={{.86f,.16f,.52f},{.28f,.72f,.30f},{.88f,.14f,.16f},{.96f,.78f,.14f},{.16f,.38f,.90f},
            {.30f,.30f,.33f},{.92f,.93f,.95f},{.52f,.22f,.80f},{.95f,.50f,.14f},{.14f,.70f,.74f}};
            Color tint=palette[size_t(std::max(b.tint,0))%10];const float glow[]={tint.r*.14f,tint.g*.14f,tint.b*.14f,1};glMaterialfv(GL_FRONT_AND_BACK,GL_EMISSION,glow);
            if(b.round){float matrix[16];b.renderPose.getColumnMajor44(matrix);glPushMatrix();glMultMatrixf(matrix);orb(b.half.x,tint);glPopMatrix();}else cube(b,tint);
            const float off[]={0,0,0,1};glMaterialfv(GL_FRONT_AND_BACK,GL_EMISSION,off);return;}
        bool floor=b.renderPose.t.y<0;const float glow[]={.10f,.11f,.12f,1};glMaterialfv(GL_FRONT_AND_BACK,GL_EMISSION,glow);
        cube(b,floor?Color{.34f,.37f,.40f}:b.kind==Kind::ZeroCeiling?Color{.50f,.53f,.56f}:Color{.56f,.59f,.60f});
        const float off[]={0,0,0,1};glMaterialfv(GL_FRONT_AND_BACK,GL_EMISSION,off);return;
    }
    if(b.kind==Kind::GlassShard || b.kind==Kind::Valley)return;
    if(b.kind==Kind::OpenFloor){openFloor(b,shadow);return;}
    if(b.kind==Kind::Workshop || b.kind==Kind::ShelfPart || b.kind==Kind::Crate || b.kind==Kind::CrateChunk){workshopSolid(b,shadow);return;}
    if(b.kind==Kind::DemoRabbit){glPushMatrix();glTranslatef(b.renderPose.t.x,b.renderPose.t.y,b.renderPose.t.z);rabbitView();glPopMatrix();return;}
    if(b.kind==Kind::DemoControl){bool on=renderState.stations[size_t(b.demo)].running;
        const float emission[]={on?.04f:.18f,on?.24f:.015f,.025f,1};glMaterialfv(GL_FRONT_AND_BACK,GL_EMISSION,emission);
        cube(b,on?Color{.275f,.784f,.471f}:Color{.922f,.353f,.314f});const float off[]={0,0,0,1};glMaterialfv(GL_FRONT_AND_BACK,GL_EMISSION,off);return;}
    cube(b,shadow?Color{1,1,1}:b.kind==Kind::DemoBase?(b.half.y<.1f?Color{.42f,.48f,.52f}:Color{.10f,.17f,.20f}):b.kind==Kind::Block?Color{.88f,.51f,.17f}:Color{.18f,.24f,.29f});
}
void demoFixtures(bool shadow){
    // Pipework and outline lettering only change when a switch changes. Cache
    // their GL commands instead of rebuilding hundreds of glyph calls/frame.
    unsigned key=(renderState.stations[0].running?1u:0u)|(renderState.stations[1].running?2u:0u)|(renderState.stations[2].running?4u:0u);GLuint& list=shadow?demoFixtureDepth:demoFixtureLists[key];
    if(list){glCallList(list);return;}if(!shadow)ensureDemoFont();list=glGenLists(1);require(list!=0,"Cannot cache demo fixtures.");glNewList(list,GL_COMPILE_AND_EXECUTE);
    glTexCoord3f(0,0,0);const Color steel{.24f,.34f,.39f};PhVec3 tank=demos::center(demos::Tank);
    for(float x:{-6.2f,6.2f})for(float z:{-5.f,5.f})decoration(tank+PhVec3(x,3,z),{.065f,3,.065f},steel);
    for(float y:{.12f,6.f}){for(float x:{-6.2f,6.2f})decoration(tank+PhVec3(x,y,0),{.065f,.065f,5.05f},steel);
        for(float z:{-5.f,5.f})decoration(tank+PhVec3(0,y,z),{6.25f,.065f,.065f},steel);}
    for(unsigned station=0;station<demos::Count;++station){PhVec3 p=demos::center(station);float top=station==demos::Tank?7.35f:physics.rabbit.height+1.15f;
        float offset=station==demos::Tank?-2.7f:.65f;
        if(station!=demos::Waterfall){ // The waterfall's source is its spring, not a pipe.
        decoration(p+PhVec3(-4,top*.5f,0),{.12f,top*.5f,.12f},steel);
        decoration(p+PhVec3((-4+offset)*.5f,top,0),{(4+offset)*.5f+.12f,.12f,.15f},steel);
        decoration(p+PhVec3(offset,top-.18f,0),{.48f,.16f,.48f},renderState.stations[station].running?Color{.13f,.8f,.55f}:steel);}
        if(!shadow){PhVec3 c=demos::control(station);
            demoText(c+PhVec3(.18f,1.0f,2.28f),demos::name(station),.33f,{.88f,.95f,.98f});
            demoText(c+PhVec3(.18f,.59f,2.28f),"WALK UP AND PRESS E",.24f,{.45f,.78f,.86f});
            demoText(c+PhVec3(.20f,-.22f,.70f),renderState.stations[station].running?"STOP":"START",.32f,{.95f,.99f,.94f});
            demoText(c+PhVec3(.18f,-.95f,2.28f),renderState.stations[station].running?"RUNNING / PRESS E TO STOP":"OFF / PRESS E TO START",.23f,{.72f,.82f,.84f});}
    }
    if(!shadow){demoText({-26,5.8f,16},"WATER DEMOS",.72f,{.83f,.95f,.92f});demoText({-26,5.0f,16},"WALK UP TO A SWITCH AND PRESS E",.25f,{.48f,.84f,.90f});}
    glEndList();
}
void zerogFixtures(){
    // Static dressing for the bridge and chamber; cached like the station pipework.
    static GLuint list=0;if(list){glCallList(list);return;}ensureDemoFont();list=glGenLists(1);require(list!=0,"Cannot cache zero-G fixtures.");glNewList(list,GL_COMPILE_AND_EXECUTE);
    glTexCoord3f(0,0,0);const Color steel{.24f,.34f,.39f};
    const float mid=(zerog::bridgeZ0+zerog::bridgeZ1)*.5f,halfDeck=(zerog::bridgeZ1-zerog::bridgeZ0)*.5f;
    // Portal at the bridge's start.
    for(float side:{-1.f,1.f})decoration({zerog::bridgeStart+.6f,3.6f,mid+side*(halfDeck+.2f)},{.2f,3.6f,.2f},steel);
    decoration({zerog::bridgeStart+.6f,7.6f,mid},{.22f,.6f,halfDeck+.6f},Color{.10f,.14f,.17f});
    // Signage: the title over the bridge portal, a hint on the chamber's outer wall.
    const char* title="TEST AREAS";const char* hint="ZERO G";
    demoText({10.7f,7.4f,mid-demoTextWidth(title,.62f)*.5f},title,.62f,{.83f,.95f,.98f},-90);
    demoText({22.9f,5.f,mid-demoTextWidth(hint,.62f)*.5f},hint,.62f,{.83f,.95f,.98f},-90);
    glEndList();
}
void demoGlass(){
    glDisable(GL_TEXTURE_2D);glDisable(GL_LIGHTING);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);glDisable(GL_CULL_FACE);
    // Draw the four transparent panes without writing depth, so fluid surface
    // reconstruction can still see water through the container's front wall.
    PhVec3 eye=gunMode?player.position:cameraTarget+cameraDirection()*distance;
    std::vector<const Box*> panes;for(const auto& b:renderState.boxes)if(b.kind==shooter::BodyKind::DemoGlass || b.kind==shooter::BodyKind::GlassShard || b.kind==shooter::BodyKind::GlassRabbit || b.kind==shooter::BodyKind::GlassRabbitShard)panes.push_back(&b);
    std::sort(panes.begin(),panes.end(),[&](const Box* a,const Box* b){return (a->renderPose.t-eye).magnitudeSquared()>(b->renderPose.t-eye).magnitudeSquared();});
    for(const auto* b:panes){bool scaled=beginVacuumScale(*b);if(b->kind==shooter::BodyKind::GlassShard){glEnable(GL_LIGHTING);glassShard(*b);glDisable(GL_LIGHTING);}
    else if(b->kind==shooter::BodyKind::GlassRabbit || b->kind==shooter::BodyKind::GlassRabbitShard){float matrix[16];b->renderPose.getColumnMajor44(matrix);glPushMatrix();glMultMatrixf(matrix);
        if(b->kind==shooter::BodyKind::GlassRabbit){glScalef(1.68720746f,1.68720746f,1.68720746f);rabbitView(true);}
        else if(b->rabbitShard){glEnable(GL_LIGHTING);glColor4f(.48f,.83f,.89f,.38f);glBegin(GL_TRIANGLES);const auto& v=b->rabbitShard->triangles;
            for(size_t i=0;i+2<v.size();i+=3){PhVec3 n=(v[i+1]-v[i]).cross(v[i+2]-v[i]);if(n.magnitudeSquared()>1e-10f)n.normalize();glNormal3fv(&n.x);for(unsigned j=0;j<3;++j)glVertex3fv(&v[i+j].x);}glEnd();glDisable(GL_LIGHTING);}glPopMatrix();}
    else cube(*b,{.35f,.75f,.83f},.055f);endVacuumScale(scaled);}
    glDepthMask(GL_TRUE);glDisable(GL_BLEND);glEnable(GL_LIGHTING);
}

#include "house_render.inl"
