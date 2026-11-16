void orb(float radius,Color tint,float alpha=1){
    color(tint,alpha);
    for(int row=0;row<10;++row){float a=-1.5707963f+row*3.14159265f/10,b=a+3.14159265f/10;glBegin(GL_QUAD_STRIP);
        for(int i=0;i<=20;++i)for(float p:{a,b}){float angle=i*6.2831853f/20;PhVec3 n(cosf(p)*cosf(angle),sinf(p),cosf(p)*sinf(angle));
            glNormal3fv(&n.x);glVertex3f(n.x*radius,n.y*radius,n.z*radius);}glEnd();}
}
void iceBody(const Box& body,bool shadow=false){
    if(!body.ice || body.ice->triangles.empty())return;
    float matrix[16];body.renderPose.getColumnMajor44(matrix);glPushMatrix();glMultMatrixf(matrix);
    if(!shadow){glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);color({.62f,.82f,.87f},.76f);
        const float spec[]={.9f,.95f,1.f,1};glMaterialfv(GL_FRONT_AND_BACK,GL_SPECULAR,spec);glMaterialf(GL_FRONT_AND_BACK,GL_SHININESS,90);}
    glBegin(GL_TRIANGLES);const auto& t=body.ice->triangles;for(size_t i=0;i+2<t.size();i+=3){PhVec3 normal=(t[i+1]-t[i]).cross(t[i+2]-t[i]);if(normal.magnitudeSquared()>1e-10f)normal.normalize();
        glNormal3fv(&normal.x);glVertex3fv(&t[i].x);glVertex3fv(&t[i+1].x);glVertex3fv(&t[i+2].x);}glEnd();
    if(!shadow)glDisable(GL_BLEND);glPopMatrix();
}
void combatBody(const Box& body){
    if(body.kind==shooter::BodyKind::Ice){iceBody(body);return;}
    if(body.kind==shooter::BodyKind::Ball){float matrix[16];body.renderPose.getColumnMajor44(matrix);glPushMatrix();glMultMatrixf(matrix);orb(.25f,body.explosiveBall?Color{1.f,.32f,.04f}:Color{.40f,.80f,.125f});glPopMatrix();return;}
    if(body.kind==shooter::BodyKind::Grenade){float matrix[16];body.renderPose.getColumnMajor44(matrix);glPushMatrix();glMultMatrixf(matrix);
        float br,bg,bb;shooter::bombColor(body.bomb,br,bg,bb);orb(.22f,{br*.28f,bg*.28f,bb*.28f});glDisable(GL_LIGHTING);color(body.life<.4f?Color{1,.8f,.9f}:Color{br,bg,bb});glLineWidth(3);
        for(int plane=0;plane<3;++plane){glBegin(GL_LINE_LOOP);for(int i=0;i<32;++i){float a=i*6.2831853f/32,c=cosf(a)*.225f,s=sinf(a)*.225f;
            if(plane==0)glVertex3f(c,s,0);else if(plane==1)glVertex3f(0,c,s);else glVertex3f(s,0,c);}glEnd();}
        glEnable(GL_LIGHTING);glPopMatrix();return;}
    Color tint=body.kind==shooter::BodyKind::Target?Color{.84f,.40f,.15f}:body.kind==shooter::BodyKind::Debris?Color{.42f,.49f,.53f}:Color{.19f,.24f,.28f};
    cube(body,tint);
    if(body.kind!=shooter::BodyKind::Target)return;
    float matrix[16];body.renderPose.getColumnMajor44(matrix);glPushMatrix();glMultMatrixf(matrix);
    glDisable(GL_LIGHTING);glLineWidth(3);color(body.health<40?Color{1,.84f,.25f}:Color{.91f,.91f,.83f});
    for(int plane=0;plane<3;++plane)for(float sign:{-1.f,1.f}){
        glBegin(GL_LINE_LOOP);for(int i=0;i<32;++i){float a=i*6.2831853f/32,c=cosf(a)*.36f,s=sinf(a)*.36f;
            if(plane==0)glVertex3f(c,s,sign*.657f);else if(plane==1)glVertex3f(sign*.657f,c,s);else glVertex3f(s,sign*.657f,c);}glEnd();
    }
    glEnable(GL_LIGHTING);glPopMatrix();
}
// A gravity bomb's sphere: a glowing core, three great circles at its edge, and rings that
// show what it does (out for the repulsor, up for lift, down for crush, none for zero-g).
void gravityBombEffect(const shooter::Effect& effect,float fraction){
    float r,g,b;shooter::bombColor(effect.bomb,r,g,b);
    float fade=std::min(1.f,effect.age/.25f)*std::min(1.f,(1.f-fraction)/.12f),pulse=.75f+.25f*sinf(effect.age*7.f);
    orb(.18f,{r,g,b},fade*.65f*pulse);
    color({r,g,b},fade*.55f);glLineWidth(2);
    for(int plane=0;plane<3;++plane){glBegin(GL_LINE_LOOP);float radius=effect.radius*std::min(1.f,.25f+effect.age*3.f);
        for(int i=0;i<48;++i){float a=i*6.2831853f/48,c=cosf(a)*radius,s=sinf(a)*radius;if(plane==0)glVertex3f(c,s,0);else if(plane==1)glVertex3f(0,c,s);else glVertex3f(s,0,c);}glEnd();}
    for(int ring=0;ring<4;++ring){float t=fmodf(effect.age*.8f+float(ring)*.25f,1.f),radius=effect.radius*.8f*(effect.bomb==shooter::BombRepulsor?t:effect.bomb==shooter::BombCrush?1.f-t*.4f:.55f),
            height=effect.bomb==shooter::BombLift?(t-.5f)*effect.radius*1.4f:effect.bomb==shooter::BombCrush?(.5f-t)*effect.radius*1.4f:0.f;
        color({r,g,b},fade*(effect.bomb==shooter::BombZeroG?.18f:.45f)*(1.f-t));glLineWidth(2);glBegin(GL_LINE_LOOP);
        for(int i=0;i<40;++i){float a=i*6.2831853f/40;glVertex3f(cosf(a)*radius,height,sinf(a)*radius);}glEnd();}
}
void combatEffects(){
    if(renderState.effects.empty() && renderState.iceSparks.empty())return;
    glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE);glDepthMask(GL_FALSE);
    for(const auto& effect:renderState.effects){float fraction=std::clamp(effect.age/effect.duration,0.f,1.f),alpha=1-fraction;
        if(effect.kind==shooter::EffectKind::Tracer){color({1,.75f,.28f},alpha);glLineWidth(2);glBegin(GL_LINES);
            glVertex3fv(&effect.from.x);glVertex3fv(&effect.position.x);glEnd();continue;}
        if(effect.kind==shooter::EffectKind::Snow){PhVec3 axis=effect.position-effect.from,side=axis.cross(PhVec3(0,1,0));
            if(side.magnitudeSquared()<.001f)side=PhVec3(1,0,0);else side.normalize();PhVec3 up=side.cross(axis);up.normalize();
            color({.75f,.90f,1.f},alpha*.8f);glPointSize(3);glBegin(GL_POINTS);for(int i=0;i<70;++i){float t=fmodf(float(i)*.173f+fraction*.45f,1.f),a=float(i)*2.39996f,r=t*(.12f+effect.radius*1.4f)*sqrtf(float((i*17)%67)/67.f);
                PhVec3 p=effect.from+axis*t+side*(cosf(a)*r)+up*(sinf(a)*r);glVertex3fv(&p.x);}glEnd();glPointSize(1);continue;}
        if(effect.kind==shooter::EffectKind::Implosion && effect.age<0)continue;
        glPushMatrix();glTranslatef(effect.position.x,effect.position.y,effect.position.z);
        if(effect.kind==shooter::EffectKind::Gravity){gravityBombEffect(effect,fraction);glPopMatrix();continue;}
        if(effect.kind==shooter::EffectKind::Explosion){orb(.15f+fraction*effect.radius*.4f,{1,.45f,.06f},alpha*.24f);color({1,.67f,.20f},alpha*.8f);glLineWidth(2);
            for(int plane=0;plane<3;++plane){glBegin(GL_LINE_LOOP);float radius=.15f+fraction*effect.radius;
                for(int i=0;i<40;++i){float a=i*6.2831853f/40,c=cosf(a)*radius,s=sinf(a)*radius;
                    if(plane==0)glVertex3f(c,s,0);else if(plane==1)glVertex3f(0,c,s);else glVertex3f(s,0,c);}glEnd();}
        }else{alpha=.65f+.2f*sinf(effect.age*8);
            orb(.16f,{.8f,.55f,1},alpha);
        }
        glPopMatrix();
    }
    glPointSize(5);glBegin(GL_POINTS);for(const auto& spark:renderState.iceSparks){float fade=std::clamp(1.f-spark.age/2.f,0.f,1.f);
        color({.62f,.9f,1.f},fade*.95f);glVertex3fv(&spark.position.x);}glEnd();glPointSize(1);
    glDepthMask(GL_TRUE);glDisable(GL_BLEND);glEnable(GL_LIGHTING);
}
