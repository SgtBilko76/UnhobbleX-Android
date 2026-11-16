#include "view_culling.h"
#include "debris_render.inl"
#include "demo_render.inl"
#include "hurricane_render.inl"
#include "waterfall_render.inl"
GLuint legacyProgram=0;
// Local bounding sphere of each imported object, built once.
struct ObjectBounds {PhVec3 center;float radius=-1;};
const ObjectBounds& objectBounds(unsigned index){
    static std::vector<ObjectBounds> cache;auto& level=physics.legacy;if(cache.size()<level.objects.size())cache.resize(level.objects.size());
    auto& b=cache[index];if(b.radius>=0)return b;
    const auto& vertices=level.objects[index].vertices;PhVec3 low(1e9f,1e9f,1e9f),high=-low;for(const auto& v:vertices){low.min(v);high.max(v);}
    b.center=(low+high)*.5f;b.radius=0;for(const auto& v:vertices)b.radius=std::max(b.radius,(v-b.center).magnitude());return b;
}
// Bodies drawn from their box or a shape near it. Combat props get room for their
// dressing; rabbits and ice draw their own meshes, so they are never skipped.
bool bodyInView(const Box& b,const ViewVolume& view){
    using K=shooter::BodyKind;
    if(b.legacyObject>=0){const auto& bounds=objectBounds(unsigned(b.legacyObject));return view.sphere(b.renderPose*bounds.center,bounds.radius);}
    if(b.kind==K::DemoRabbit || b.kind==K::GlassRabbit || b.kind==K::GlassRabbitShard || b.kind==K::Ice)return true;
    return view.sphere(b.renderPose.t,b.half.magnitude()*1.5f+.5f);
}
void legacyGeometry(bool shadow=false){
    auto& level=physics.legacy;PhMat34 identity;identity.id();ViewVolume view;view.capture();
    for(unsigned i=0;i<level.objects.size();++i)if(level.objects[i].kind==0){const auto& bounds=objectBounds(i);
        if(!viewCulling || view.sphere(level.objects[i].pose*bounds.center,bounds.radius))level.drawObject(i,level.objects[i].pose,shadow);}
    for(const auto& b:renderState.boxes){if(viewCulling && !bodyInView(b,view))continue;bool scaled=beginVacuumScale(b);if(b.demo>=0)demoSolid(b,shadow);else if(b.legacyObject>=0){const auto& object=level.objects[size_t(b.legacyObject)];if(object.name!="Cube.029" || object.kind!=1)level.drawObject(unsigned(b.legacyObject),b.renderPose,shadow);}
        else if(b.legacyObject<0){if(shadow && b.kind==shooter::BodyKind::Ice)iceBody(b,true);else if(shadow && b.kind==shooter::BodyKind::Ball){float matrix[16];b.renderPose.getColumnMajor44(matrix);glPushMatrix();glMultMatrixf(matrix);orb(.25f,{1,1,1});glPopMatrix();}else if(shadow)cube(b,{1,1,1});else combatBody(b);}endVacuumScale(scaled);}
    glDisable(GL_CULL_FACE);for(const auto& c:renderState.curtains)level.drawObject(c.object,identity,shadow,&c.positions,&c.normals);
    drawRocks();demoFixtures(shadow);houseFixtures(shadow);workshopFixed(shadow,view);
    const bool valley=!viewCulling || view.box({23,-2,72},{73,26,148}),island=!viewCulling || view.box({12,-1,27},{60,36,75});
    if(valley)waterfallFixtures();if(!shadow){zerogFixtures();if(island)hurricaneFixtures();if(valley)waterfallSign();if(!viewCulling || view.box({workshop::westOuter()-2,6,workshop::bridgeZ-8},{workshop::westOuter(),9,workshop::bridgeZ+8}))workshopSign();}
}
// Draw a complete world-fixed sky sphere using the imported sky material.
// Its radius encloses the entire playable map and keeps its direction fixed.
void legacySky(){
    auto& level=physics.legacy;GLuint sky=0;
    for(const auto& object:level.objects)if(object.kind==5){
        for(const auto& triangle:object.triangles){unsigned tex=level.materials[triangle.material].texture;
            if(tex && tex<=level.textures.size()){sky=level.textures[tex-1];break;}}
        if(sky)break;
    }
    if(!sky)return;
    glDisable(GL_LIGHTING);glDisable(GL_CULL_FACE);glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);
    glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,sky);glColor3f(1,1,1);
    glPushMatrix();
    static GLuint sphere=0;if(sphere)glCallList(sphere);else{sphere=glGenLists(1);require(sphere!=0,"Cannot cache sky sphere.");glNewList(sphere,GL_COMPILE_AND_EXECUTE);
    constexpr int bands=32,segments=96;constexpr float pi=3.14159265358979323846f,radius=5000.f;
    for(int y=0;y<bands;++y){float v0=float(y)/bands,v1=float(y+1)/bands;
        float a0=(v0-.5f)*pi,a1=(v1-.5f)*pi;glBegin(GL_QUAD_STRIP);
        for(int x=0;x<=segments;++x){float u=float(x)/segments,azimuth=u*2*pi;
            for(float v:{v0,v1}){float a=v==v0?a0:a1,ring=cosf(a)*radius;
                glTexCoord2f(u*2.f,v);glVertex3f(cosf(azimuth)*ring,sinf(a)*radius,sinf(azimuth)*ring);}}
        glEnd();}
    glEndList();}
    glPopMatrix();glDisable(GL_TEXTURE_2D);glEnable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);glEnable(GL_LIGHTING);
}
void legacyWorld(PhVec3 eye){
    auto& level=physics.legacy;level.loadTextures();glDisable(GL_FOG);glDisable(GL_CULL_FACE);
    glDisable(GL_LIGHTING);glDepthMask(GL_FALSE);glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();
    int vw=graphics.hud?width-330:width,vh=graphics.hud?height-130:height;gluPerspective(gunMode?65:43,double(vw)/vh,.1,20000);glMatrixMode(GL_MODELVIEW);
    legacySky();
    glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);glDepthMask(GL_TRUE);glEnable(GL_LIGHTING);
    if(waterRenderer.available){
        if(!legacyProgram)legacyProgram=waterRenderer.program(R"GLSL(#version 120
uniform mat4 inverseView,lightMatrix;
varying vec3 world,normal,uv;varying vec4 tint,shadow;
void main(){vec4 p=gl_ModelViewMatrix*gl_Vertex;world=(inverseView*p).xyz;
normal=mat3(inverseView)*gl_NormalMatrix*gl_Normal;uv=gl_MultiTexCoord0.xyz;tint=gl_Color;
shadow=lightMatrix*vec4(world,1.0);gl_Position=gl_ProjectionMatrix*p;}
)GLSL",R"GLSL(#version 120
uniform sampler2D baseTexture,shadowTexture,solidShadowTexture;uniform vec3 eye;uniform float shadowEnabled,shadowSize,shadowTaps;
varying vec3 world,normal,uv;varying vec4 tint,shadow;
void main(){if(uv.z>1.5){float a=texture2D(baseTexture,uv.xy).a;if(a<.02)discard;gl_FragColor=vec4(tint.rgb,a);return;}
vec3 n=normalize(normal);if(!gl_FrontFacing)n=-n;
vec3 light=normalize(vec3(-.5,1.,-.3));float diffuse=max(0.,dot(n,light));
vec3 q=shadow.xyz/shadow.w*.5+.5;float visibility=1.;
if(shadowEnabled>.5 && q.x>0. && q.x<1. && q.y>0. && q.y<1. && q.z<1.){
 // Coarser maps cover more world space per texel and need a larger depth
 // tolerance to prevent diagonal self-shadowing stripes on flat surfaces.
 float coarseness=max(0.,2048./shadowSize-1.);
 float bias=max(.0008+.0003*coarseness,(.0018+.0004*coarseness)*(1.-diffuse));
 if(shadowTaps<2.)visibility=mix(step(q.z-bias,texture2D(shadowTexture,q.xy).r),step(q.z-bias,texture2D(solidShadowTexture,q.xy).r),.4);
 else{visibility=0.;
  for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){vec2 uv=q.xy+vec2(float(x),float(y))/shadowSize;visibility+=mix(step(q.z-bias,texture2D(shadowTexture,uv).r),step(q.z-bias,texture2D(solidShadowTexture,uv).r),.4);}
  visibility/=9.;}}
vec3 albedo=tint.rgb;if(uv.z>.5)albedo*=texture2D(baseTexture,uv.xy).rgb;
vec3 ambient=vec3(.28,.32,.27)+vec3(.1,.11,.14)*max(0.,n.y);
vec3 result=albedo*(ambient+vec3(.95,.89,.72)*diffuse*visibility);
float spec=pow(max(0.,dot(reflect(-light,n),normalize(eye-world))),48.);
result+=gl_FrontMaterial.specular.rgb*spec*visibility*.35+gl_FrontMaterial.emission.rgb;
float fog=clamp((length(world-eye)-55.)/120.,0.,.5);result=mix(result,vec3(.37,.44,.34),fog);
if(tint.a<.99){float iceFresnel=pow(1.-abs(dot(n,normalize(eye-world))),3.);result=mix(result,vec3(.43,.73,.78),.48)+vec3(.24,.33,.36)*iceFresnel;}
gl_FragColor=vec4(result,tint.a);}
)GLSL");
        auto& gl=waterRenderer.gl;gl.UseProgram(legacyProgram);
        float view[16],inverse[16];glGetFloatv(GL_MODELVIEW_MATRIX,view);PhMat34 v,inv;v.setColumnMajor44(view);v.getInverseRT(inv);inv.getColumnMajor44(inverse);
        gl.UniformMatrix4fv(gl.GetUniformLocation(legacyProgram,"inverseView"),1,GL_FALSE,inverse);
        gl.UniformMatrix4fv(gl.GetUniformLocation(legacyProgram,"lightMatrix"),1,GL_FALSE,waterRenderer.lightMatrix);
        gl.Uniform3f(gl.GetUniformLocation(legacyProgram,"eye"),eye.x,eye.y,eye.z);
        gl.Uniform1i(gl.GetUniformLocation(legacyProgram,"baseTexture"),0);waterRenderer.shadowUniforms(legacyProgram,1);waterRenderer.uniform(legacyProgram,"shadowSize",float(waterRenderer.shadowSide));waterRenderer.uniform(legacyProgram,"shadowTaps",float(waterRenderer.quality.shadowTaps));gl.ActiveTexture(water::Texture0);
    }
    legacyGeometry();if(waterRenderer.available)waterRenderer.fixed();glDisable(GL_TEXTURE_2D);demoGlass();
}
