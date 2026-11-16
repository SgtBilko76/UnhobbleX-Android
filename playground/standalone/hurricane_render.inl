// Cached low-poly island dressing. The vortex itself is produced by the real
// water and loose objects in the force field, not a separate particle system.
void hurricaneFixtures(){
    static GLuint list=0;if(list){glCallList(list);return;}list=glGenLists(1);require(list!=0,"Cannot cache hurricane island.");glNewList(list,GL_COMPILE_AND_EXECUTE);
    glDisable(GL_TEXTURE_2D);glTexCoord3f(0,0,0);
    for(int i=0;i<8;++i){float a=float(i)*6.2831853f/8.f,x=36+cosf(a)*18,z=51+sinf(a)*18;
        if(i==0){x=54.3f;z=57.2f;}else if(i==1){x=24.678f;z=46.028f;}else if(i==5){x=54.322f;z=32.622f;}else if(i==6){x=27.75f;z=30.75f;}
        decoration({x,2.4f,z},{.23f,2.4f,.23f},{.38f,.25f,.14f});
        for(int j=0;j<6;++j){float t=float(j)*6.2831853f/6.f;PhVec3 tip(x+cosf(t)*3.2f,4.0f,z+sinf(t)*3.2f),center(x,5,z),side(-sinf(t)*.65f,0,cosf(t)*.65f);
            color(j%2?Color{.18f,.48f,.16f}:Color{.28f,.58f,.20f});glBegin(GL_TRIANGLES);glNormal3f(0,1,0);glVertex3f(center.x,center.y,center.z);glVertex3f(tip.x+side.x,tip.y,tip.z+side.z);glVertex3f(tip.x-side.x,tip.y,tip.z-side.z);glEnd();}}
    // Thin translucent spiral bands make the active wind visible before water is fired.
    glDisable(GL_LIGHTING);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);
    glLineWidth(3);
    for(int arm=0;arm<4;++arm){glBegin(GL_LINE_STRIP);for(int i=0;i<=180;++i){float y=float(i)*.15f,r=1.4f+y*.36f,a=float(i)*.12f+float(arm)*1.5707963f;
        glColor4f(.42f,.72f,.82f,.32f);glVertex3f(36+cosf(a)*r,y+.4f,51+sinf(a)*r);}glEnd();}
    glDepthMask(GL_TRUE);glDisable(GL_BLEND);glEnable(GL_LIGHTING);
    const char* title="HURRICANE";demoText({36.25f+demoTextWidth(title,.45f)*.5f,8.1f,28.8f},title,.45f,{.75f,.93f,.96f},180);
    glEndList();
}
