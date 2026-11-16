void glassShard(const Box& body,bool shadow=false){
    if(!body.glassShape)return;auto& piece=*body.glassShape;const auto& outline=piece.outline;
    float matrix[16];body.renderPose.getColumnMajor44(matrix);glPushMatrix();glMultMatrixf(matrix);glTexCoord3f(0,0,0);
    if(!shadow){color({.48f,.83f,.89f},.22f);const float shine[]={.95f,.99f,1,1};glMaterialfv(GL_FRONT_AND_BACK,GL_SPECULAR,shine);glMaterialf(GL_FRONT_AND_BACK,GL_SHININESS,100);}
    for(float sign:{-1.f,1.f}){glNormal3f(0,0,sign);glBegin(GL_TRIANGLE_FAN);
        if(sign>0)for(const auto& p:outline)glVertex3f(p.x,p.y,.04f);else for(size_t i=outline.size();i-->0;)glVertex3f(outline[i].x,outline[i].y,-.04f);glEnd();}
    glBegin(GL_QUADS);for(size_t i=0;i<outline.size();++i){const auto& a=outline[i];const auto& b=outline[(i+1)%outline.size()];PhVec3 n(b.y-a.y,a.x-b.x,0);n.normalize();glNormal3fv(&n.x);
        glVertex3f(a.x,a.y,-.04f);glVertex3f(b.x,b.y,-.04f);glVertex3f(b.x,b.y,.04f);glVertex3f(a.x,a.y,.04f);}glEnd();
    if(!shadow){glDisable(GL_LIGHTING);color({.78f,.94f,.98f},.70f);glLineWidth(1);for(float z:{-.04f,.04f}){glBegin(GL_LINE_LOOP);for(const auto& p:outline)glVertex3f(p.x,p.y,z);glEnd();}glEnable(GL_LIGHTING);}
    glPopMatrix();
}
// Broken glass is translucent, so its shards go into the sun shadow map the way water droplets do:
// after the solid-only depth copy, which gives the same lighter shadow as the water.
void glassShadowCasters(){
    for(const auto& b:renderState.boxes){
        bool scaled=beginVacuumScale(b);if(b.kind==shooter::BodyKind::GlassShard)glassShard(b,true);
        else if(b.kind==shooter::BodyKind::GlassRabbitShard && b.rabbitShard){
            float matrix[16];b.renderPose.getColumnMajor44(matrix);glPushMatrix();glMultMatrixf(matrix);
            glBegin(GL_TRIANGLES);for(const auto& v:b.rabbitShard->triangles)glVertex3fv(&v.x);glEnd();glPopMatrix();}
        endVacuumScale(scaled);}
}
