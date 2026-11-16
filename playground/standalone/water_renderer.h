// Screen-space fluid: render-only smoothed ellipsoid depth, thickness and
// perspective-aware reconstruction; opaque or refractive shading. CPU physics is untouched.
// Algorithm background: https://developer.download.nvidia.com/tools/docs/Fluid_Rendering_Alice.pdf
// OpenGL entry points are resolved at runtime; unsupported drivers keep particles.
#pragma once

namespace water {
constexpr GLenum Framebuffer=0x8D40, ColorAttachment=0x8CE0, DepthAttachment=0x8D00,
    FramebufferComplete=0x8CD5, RGBA16F=0x881A, RGBA32F=0x8814, Depth24=0x81A6, ClampEdge=0x812F,
    VertexShader=0x8B31, FragmentShader=0x8B30, CompileStatus=0x8B81, LinkStatus=0x8B82,
    Texture0=0x84C0, TimeElapsed=0x88BF, QueryAvailable=0x8867, QueryResult=0x8866;
struct API {
    void (APIENTRY *GenFramebuffers)(GLsizei,GLuint*)=nullptr;
    void (APIENTRY *DeleteFramebuffers)(GLsizei,const GLuint*)=nullptr;
    void (APIENTRY *BindFramebuffer)(GLenum,GLuint)=nullptr;
    void (APIENTRY *FramebufferTexture2D)(GLenum,GLenum,GLenum,GLuint,GLint)=nullptr;
    GLenum (APIENTRY *CheckFramebufferStatus)(GLenum)=nullptr;
    GLuint (APIENTRY *CreateShader)(GLenum)=nullptr;
    void (APIENTRY *ShaderSource)(GLuint,GLsizei,const char* const*,const GLint*)=nullptr;
    void (APIENTRY *CompileShader)(GLuint)=nullptr;
    void (APIENTRY *GetShaderiv)(GLuint,GLenum,GLint*)=nullptr;
    void (APIENTRY *GetShaderInfoLog)(GLuint,GLsizei,GLsizei*,char*)=nullptr;
    void (APIENTRY *DeleteShader)(GLuint)=nullptr;
    GLuint (APIENTRY *CreateProgram)()=nullptr;
    void (APIENTRY *AttachShader)(GLuint,GLuint)=nullptr;
    void (APIENTRY *LinkProgram)(GLuint)=nullptr;
    void (APIENTRY *GetProgramiv)(GLuint,GLenum,GLint*)=nullptr;
    void (APIENTRY *GetProgramInfoLog)(GLuint,GLsizei,GLsizei*,char*)=nullptr;
    void (APIENTRY *DeleteProgram)(GLuint)=nullptr;
    void (APIENTRY *UseProgram)(GLuint)=nullptr;
    GLint (APIENTRY *GetUniformLocation)(GLuint,const char*)=nullptr;
    void (APIENTRY *Uniform1i)(GLint,GLint)=nullptr;
    void (APIENTRY *Uniform1f)(GLint,GLfloat)=nullptr;
    void (APIENTRY *Uniform2f)(GLint,GLfloat,GLfloat)=nullptr;
    void (APIENTRY *Uniform3f)(GLint,GLfloat,GLfloat,GLfloat)=nullptr;
    void (APIENTRY *UniformMatrix4fv)(GLint,GLsizei,GLboolean,const GLfloat*)=nullptr;
    void (APIENTRY *BindAttribLocation)(GLuint,GLuint,const char*)=nullptr;
    void (APIENTRY *GenBuffers)(GLsizei,GLuint*)=nullptr;
    void (APIENTRY *DeleteBuffers)(GLsizei,const GLuint*)=nullptr;
    void (APIENTRY *BindBuffer)(GLenum,GLuint)=nullptr;
    void (APIENTRY *BufferData)(GLenum,std::ptrdiff_t,const void*,GLenum)=nullptr;
    void (APIENTRY *BufferSubData)(GLenum,std::ptrdiff_t,std::ptrdiff_t,const void*)=nullptr;
    void (APIENTRY *GetBufferSubData)(GLenum,std::ptrdiff_t,std::ptrdiff_t,void*)=nullptr;
    void (APIENTRY *BindBufferBase)(GLenum,GLuint,GLuint)=nullptr;
    void (APIENTRY *DispatchCompute)(GLuint,GLuint,GLuint)=nullptr;
    void (APIENTRY *MemoryBarrier)(GLbitfield)=nullptr;
    void (APIENTRY *EnableVertexAttribArray)(GLuint)=nullptr;
    void (APIENTRY *DisableVertexAttribArray)(GLuint)=nullptr;
    void (APIENTRY *VertexAttribPointer)(GLuint,GLint,GLenum,GLboolean,GLsizei,const void*)=nullptr;
    void (APIENTRY *UniformMatrix3fv)(GLint,GLsizei,GLboolean,const GLfloat*)=nullptr;
    void (APIENTRY *ActiveTexture)(GLenum)=nullptr;
    void (APIENTRY *GenQueries)(GLsizei,GLuint*)=nullptr;
    void (APIENTRY *DeleteQueries)(GLsizei,const GLuint*)=nullptr;
    void (APIENTRY *BeginQuery)(GLenum,GLuint)=nullptr;
    void (APIENTRY *EndQuery)(GLenum)=nullptr;
    void (APIENTRY *GetQueryObjectiv)(GLuint,GLenum,GLint*)=nullptr;
    void (APIENTRY *GetQueryObjectui64v)(GLuint,GLenum,unsigned long long*)=nullptr;
    template<class T> static bool load(T& target,const char* name,const char* fallback=nullptr) {
        PROC p=wglGetProcAddress(name);
        if ((!p || p==(PROC)1 || p==(PROC)2 || p==(PROC)3 || p==(PROC)-1) && fallback) p=wglGetProcAddress(fallback);
        if (!p || p==(PROC)1 || p==(PROC)2 || p==(PROC)3 || p==(PROC)-1) return false;
        target=reinterpret_cast<T>(p);return true;
    }
    bool initialize() {
#define WATER_LOAD(name) if(!load(name,"gl" #name))return false
#define WATER_EXT(name) if(!load(name,"gl" #name,"gl" #name "EXT"))return false
        WATER_EXT(GenFramebuffers);WATER_EXT(DeleteFramebuffers);WATER_EXT(BindFramebuffer);
        WATER_EXT(FramebufferTexture2D);WATER_EXT(CheckFramebufferStatus);
        WATER_LOAD(CreateShader);WATER_LOAD(ShaderSource);WATER_LOAD(CompileShader);WATER_LOAD(GetShaderiv);
        WATER_LOAD(GetShaderInfoLog);WATER_LOAD(DeleteShader);WATER_LOAD(CreateProgram);WATER_LOAD(AttachShader);
        WATER_LOAD(LinkProgram);WATER_LOAD(GetProgramiv);WATER_LOAD(GetProgramInfoLog);WATER_LOAD(DeleteProgram);
        WATER_LOAD(UseProgram);WATER_LOAD(GetUniformLocation);WATER_LOAD(Uniform1i);WATER_LOAD(Uniform1f);
        WATER_LOAD(Uniform2f);WATER_LOAD(Uniform3f);WATER_LOAD(UniformMatrix4fv);WATER_LOAD(UniformMatrix3fv);WATER_LOAD(ActiveTexture);WATER_LOAD(BindAttribLocation);
#undef WATER_LOAD
#undef WATER_EXT
        load(GenQueries,"glGenQueries");load(DeleteQueries,"glDeleteQueries");load(BeginQuery,"glBeginQuery");
        load(EndQuery,"glEndQuery");load(GetQueryObjectiv,"glGetQueryObjectiv");load(GetQueryObjectui64v,"glGetQueryObjectui64v");
        load(GenBuffers,"glGenBuffers");load(DeleteBuffers,"glDeleteBuffers");load(BindBuffer,"glBindBuffer");load(BufferData,"glBufferData");load(BufferSubData,"glBufferSubData");
        load(GetBufferSubData,"glGetBufferSubData");load(BindBufferBase,"glBindBufferBase");load(DispatchCompute,"glDispatchCompute");load(MemoryBarrier,"glMemoryBarrier");
        load(EnableVertexAttribArray,"glEnableVertexAttribArray");load(DisableVertexAttribArray,"glDisableVertexAttribArray");load(VertexAttribPointer,"glVertexAttribPointer");
        return true;
    }
};

#include "visual_particles.h"

constexpr const char* screenVS=R"GLSL(#version 120
varying vec2 uv;
void main(){uv=gl_MultiTexCoord0.xy;gl_Position=gl_Vertex;}
)GLSL";
constexpr const char* sphereVS=R"GLSL(#version 120
uniform float radius;
varying vec2 corner,screenOffset;
varying vec3 center;
varying float speed,frost,particleScale;
void main(){
    vec4 eye=gl_ModelViewMatrix*gl_Vertex;
    corner=gl_MultiTexCoord0.xy;center=eye.xyz;speed=gl_Color.r;frost=gl_Color.g;particleScale=gl_Color.b;
    vec2 d=(gl_ModelViewMatrix*vec4(gl_Normal,0.0)).xy;float len=length(d);d=len>.0001?d/len:vec2(1.0,0.0);
    screenOffset=corner+d*dot(d,corner)*gl_MultiTexCoord0.z*2.0;
    eye.xy+=screenOffset*radius*particleScale;gl_Position=gl_ProjectionMatrix*eye;
}
)GLSL";
constexpr const char* depthFS=R"GLSL(#version 120
uniform float radius;
varying vec2 corner,screenOffset;varying vec3 center;varying float speed,frost,particleScale;
void main(){
    float r2=dot(corner,corner);if(r2>1.0)discard;
    vec3 p=center+vec3(screenOffset*radius*particleScale,sqrt(1.0-r2)*radius*particleScale);
    vec4 clip=gl_ProjectionMatrix*vec4(p,1.0);
    gl_FragDepth=clip.z/clip.w*0.5+0.5;
    gl_FragColor=vec4(-p.z,speed,frost,1.0);
}
)GLSL";
constexpr const char* thicknessFS=R"GLSL(#version 120
uniform float radius,orthographic;uniform vec2 resolution;uniform sampler2D sceneDepth;
varying vec2 corner,screenOffset;varying vec3 center;varying float speed,frost,particleScale;
float linearDepth(float z){return orthographic>0.5?0.1+z*179.9:36.0/(180.1-(2.0*z-1.0)*179.9);}
void main(){
    float r2=dot(corner,corner);if(r2>1.0)discard;
    float h=sqrt(1.0-r2)*radius*particleScale;
    float background=linearDepth(texture2D(sceneDepth,gl_FragCoord.xy/resolution).r);
    float front=-center.z-h;if(front>background)discard;
    float t=min(2.0*h,max(0.0,background-front));
    gl_FragColor=vec4(t,t*speed,t*frost,1.0);
}
)GLSL";
constexpr const char* sprayFS=R"GLSL(#version 120
uniform float radius;varying vec2 corner,screenOffset;varying vec3 center;varying float speed,frost,particleScale;
void main(){
    float r2=dot(corner,corner);if(r2>1.0)discard;
    vec3 n=vec3(corner,sqrt(1.0-r2)),p=center+vec3(screenOffset,n.z)*radius*particleScale;
    vec4 clip=gl_ProjectionMatrix*vec4(p,1.0);gl_FragDepth=clip.z/clip.w*0.5+0.5;
    vec3 key=normalize(vec3(-0.4,0.7,1.2));
    float diffuse=0.48+0.52*max(dot(n,key),0.0);
    float specular=pow(max(dot(n,normalize(key+vec3(0.0,0.0,1.0))),0.0),80.0);
    vec3 c=vec3(0.12,0.45,0.64)*diffuse+vec3(0.75,0.90,1.0)*specular;
    c+=vec3(0.12,0.22,0.28)*pow(1.0-n.z,3.0);
    gl_FragColor=vec4(mix(c,vec3(.82,.94,1.0),clamp(frost,0.0,1.0)),1.0);
}
)GLSL";
constexpr const char* smoothFS=R"GLSL(#version 120
uniform sampler2D source;uniform vec2 direction;uniform float depthFilter;
varying vec2 uv;
void main(){
    vec4 center=texture2D(source,uv);
    if(depthFilter>0.5 && center.r<=0.0){gl_FragColor=vec4(0.0);return;}
    vec4 sum=vec4(0.0);float weight=0.0;
    for(int i=-8;i<=8;++i){
        float x=float(i);vec4 sampleValue=texture2D(source,uv+x*direction);
        float w=exp(-x*x/24.0);
        if(depthFilter>0.5){
            float diff=(sampleValue.r-center.r)/0.22;
            w*=exp(-diff*diff*0.5)*step(0.0001,sampleValue.r);
        }
        sum+=sampleValue*w;weight+=w;
    }
    gl_FragColor=sum/max(0.0001,weight);
}
)GLSL";
constexpr const char* reconstructionFilterFS=R"GLSL(#version 120
uniform sampler2D source;uniform vec2 texel;uniform float projectionScale,orthographic;
varying vec2 uv;
void main(){
    vec4 center=texture2D(source,uv);if(center.a<0.01){gl_FragColor=vec4(0.0);return;}
    float radius=clamp(projectionScale*0.16/(orthographic>0.5?1.0:max(center.r,0.01)),1.0,8.0);
    vec4 sum=vec4(0.0);float total=0.0,occupied=0.0,area=0.0;
    for(int y=-8;y<=8;++y)for(int x=-8;x<=8;++x){
        vec2 offset=vec2(float(x),float(y));float distance2=dot(offset,offset);
        if(distance2>radius*radius)continue;
        float spatial=exp(-distance2/max(radius*radius*0.55,0.1));area+=spatial;
        vec4 sampleValue=texture2D(source,uv+offset*texel);if(sampleValue.a<0.01)continue;
        float difference=(sampleValue.r-center.r)/0.18;
        float w=spatial*exp(-difference*difference*0.5);sum+=sampleValue*w;total+=w;occupied+=spatial;
    }
    vec4 average=sum/max(total,0.0001);
    float support=occupied/max(area,0.0001);
    gl_FragColor=mix(center,average,support*support*0.90);
}
)GLSL";
constexpr const char* surfaceFS=R"GLSL(#version 120
uniform sampler2D surfaceDepth,thickness,sceneColor,sceneDepth;
uniform vec2 texel,invProjection;
uniform mat3 cameraWorld;
uniform float foamEnabled,warmLighting,opaqueStyle,shadowEnabled,orthographic;
uniform sampler2D shadowTexture,solidShadowTexture;uniform mat4 lightMatrix;uniform vec3 cameraOrigin;
varying vec2 uv;
float linearDepth(float z){return orthographic>0.5?0.1+z*179.9:36.0/(180.1-(2.0*z-1.0)*179.9);}
vec3 positionAt(vec2 st,float depth){return vec3((st*2.0-1.0)*invProjection*(orthographic>0.5?1.0:depth),-depth);}
float depthAt(vec2 st,float fallback){vec4 s=texture2D(surfaceDepth,st);return s.a>0.05?s.r/s.a:fallback;}
float lightVisibility(vec3 world){
    if(shadowEnabled<0.5)return 1.0;
    vec4 clip=lightMatrix*vec4(world,1.0);vec3 q=clip.xyz/clip.w*0.5+0.5;
    if(q.x<0.0 || q.x>1.0 || q.y<0.0 || q.y>1.0 || q.z>1.0)return 1.0;
    float sum=0.0;
    for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){vec2 uv=q.xy+vec2(float(x),float(y))*0.0011;float d=texture2D(shadowTexture,uv).r,solid=texture2D(solidShadowTexture,uv).r;sum+=mix(step(q.z-0.00012,d),step(q.z-0.00012,solid),0.4);}
    return sum/9.0;
}
vec3 environment(vec3 r){
    vec3 low=mix(vec3(0.025,0.05,0.08),vec3(0.085,0.045,0.025),warmLighting);
    vec3 high=mix(vec3(0.22,0.40,0.57),vec3(0.58,0.27,0.12),warmLighting);
    vec3 c=mix(low,high,smoothstep(-0.16,0.8,r.y));
    float key=pow(max(dot(r,normalize(vec3(-0.45,0.85,0.40))),0.0),65.0);
    float strip=exp(-pow((r.x-0.50)/0.10,2.0))*smoothstep(0.1,0.2,r.y)*(1.0-smoothstep(0.7,0.85,r.y));
    float rim=pow(max(dot(r,normalize(vec3(0.7,0.35,-0.6))),0.0),90.0);
    return c+vec3(2.8,3.0,3.1)*key+vec3(0.5,0.9,1.2)*strip+mix(vec3(0.3,1.1,1.5),vec3(2.0,0.65,0.2),warmLighting)*rim;
}
void main(){
    vec3 bg=pow(texture2D(sceneColor,uv).rgb,vec3(2.2));
    vec4 sampleValue=texture2D(surfaceDepth,uv);float coverage=sampleValue.a;
    vec2 data=sampleValue.rg/max(coverage,0.0001);float d=data.x;
    float bgDepth=linearDepth(texture2D(sceneDepth,uv).r);
    if(coverage<0.02 || d<=0.0 || d>bgDepth+0.012){gl_FragColor=vec4(bg,1.0);return;}
    vec3 p=positionAt(uv,d);
    vec2 ox=vec2(texel.x,0.0),oy=vec2(0.0,texel.y);
    float dl=depthAt(uv-ox,d),dr=depthAt(uv+ox,d);
    float dd=depthAt(uv-oy,d),du=depthAt(uv+oy,d);
    vec3 dx=positionAt(uv+ox,dr)-p,dx2=p-positionAt(uv-ox,dl);
    vec3 dy=positionAt(uv+oy,du)-p,dy2=p-positionAt(uv-oy,dd);
    if(abs(dx2.z)<abs(dx.z))dx=dx2;if(abs(dy2.z)<abs(dy.z))dy=dy2;
    vec3 n=normalize(cross(dx,dy));if(n.z<0.0)n=-n;
    vec3 v=orthographic>0.5?vec3(0.0,0.0,1.0):normalize(-p),worldN=normalize(cameraWorld*n),worldV=normalize(cameraWorld*v);
    if(opaqueStyle>0.5){
        vec3 light=normalize(vec3(-8.0,17.0,11.0));float diffuse=max(dot(worldN,light),0.0);
        float visibility=lightVisibility(cameraWorld*p+cameraOrigin+worldN*0.025);
        float hemisphere=clamp(worldN.y*0.5+0.5,0.0,1.0);
        vec3 illumination=vec3(0.23,0.26,0.34)+vec3(0.68,0.66,0.63)*diffuse*visibility+vec3(0.07,0.08,0.10)*hemisphere;
        float highlight=0.12*pow(max(dot(worldN,normalize(light+worldV)),0.0),65.0)*visibility;
        vec3 c=vec3(0.88,0.91,0.97)*illumination+highlight;
        gl_FragColor=vec4(mix(bg,c,smoothstep(0.03,0.95,coverage)),1.0);return;
    }
    float t=clamp(texture2D(thickness,uv).r*0.68,0.035,6.0);
    vec2 offset=n.xy*(0.009+0.010*t)/max(d*0.055,0.7);
    vec2 refractUV=clamp(uv-offset,vec2(0.002),vec2(0.998));
    if(linearDepth(texture2D(sceneDepth,refractUV).r)<d)refractUV=uv;
    vec3 transmission=exp(-vec3(0.90,0.20,0.095)*t);
    vec3 refracted=pow(texture2D(sceneColor,refractUV).rgb,vec3(2.2))*transmission;
    refracted+=vec3(0.012,0.18,0.23)*(1.0-transmission);
    float fresnel=0.025+0.975*pow(1.0-max(dot(n,v),0.0),5.0);
    vec3 reflection=environment(reflect(-worldV,worldN));
    vec3 key=normalize(vec3(-0.4,0.85,0.3));
    float specular=pow(max(dot(worldN,normalize(key+worldV)),0.0),100.0);
    // The environment is an approximation rather than the actual scene. Keep
    // some refracted scene visible at grazing angles so it cannot turn the
    // entire puddle into a flat, unrelated blue reflection.
    vec3 c=mix(refracted,reflection,clamp(0.055+fresnel*0.60,0.0,0.65))+vec3(0.85)*specular;
    float grain=sin(p.x*37.0+sin(p.z*24.0))*sin(p.z*33.0+sin(p.y*19.0));
    float foam=foamEnabled*smoothstep(0.62,0.95,data.y)*(0.14+0.86*(1.0-smoothstep(0.10,0.65,t)));
    foam*=smoothstep(-0.15,0.65,grain)*0.48;
    c=mix(c,vec3(0.78,0.94,1.0),foam);
    float frost=clamp(sampleValue.b/max(coverage,0.0001),0.0,1.0);
    c=mix(c,vec3(.72,.86,.91)*(0.72+0.28*max(dot(worldN,key),0.0)),frost*.92);
    gl_FragColor=vec4(mix(bg,c,smoothstep(0.03,0.95,coverage)),1.0);
}
)GLSL";
constexpr const char* brightFS=R"GLSL(#version 120
uniform sampler2D source;varying vec2 uv;
void main(){vec3 c=texture2D(source,uv).rgb;float b=max(c.r,max(c.g,c.b));gl_FragColor=vec4(c*max(0.0,b-0.65)/max(b,0.001),1.0);}
)GLSL";
constexpr const char* postFS=R"GLSL(#version 120
uniform sampler2D source,bloom,weaponDepth;uniform float bloomEnabled,sourceIsLinear,pixelated,hasWeapon;uniform vec2 sourceResolution;varying vec2 uv;
vec3 aces(vec3 x){return clamp((x*(2.51*x+0.03))/(x*(2.43*x+0.59)+0.14),0.0,1.0);}
void main(){
    vec2 sampleUV=mix(uv,(floor(uv*sourceResolution)+0.5)/sourceResolution,pixelated);
    vec3 c=texture2D(source,sampleUV).rgb;if(sourceIsLinear<0.5)c=pow(c,vec3(2.2));
    if(bloomEnabled>0.5 && (hasWeapon<0.5 || texture2D(weaponDepth,sampleUV).r>=0.99999))c+=texture2D(bloom,sampleUV).rgb*0.28;
    vec2 st=sampleUV*2.0-1.0;c*=1.0-0.15*dot(st,st);
    c=pow(aces(c*1.25),vec3(1.0/2.2));
    gl_FragColor=vec4(c,1.0);
}
)GLSL";
constexpr const char* floorVS=R"GLSL(#version 120
varying vec3 world;void main(){world=gl_Vertex.xyz;gl_Position=gl_ModelViewProjectionMatrix*gl_Vertex;}
)GLSL";
constexpr const char* backdropFS=R"GLSL(#version 120
uniform float warmLighting,referenceMode;varying vec2 uv;
void main(){
    if(referenceMode>0.5){gl_FragColor=vec4(vec3(mix(0.08,0.015,smoothstep(0.0,1.0,uv.y))),1.0);return;}
    vec3 c=mix(vec3(0.027,0.052,0.074),vec3(0.09,0.15,0.22),uv.y);
    vec2 a=(uv-vec2(0.30,0.58))*vec2(1.0,0.8),b=(uv-vec2(0.92,0.38))*vec2(1.0,0.8);
    c+=vec3(0.025,0.085,0.11)*exp(-dot(a,a)*12.0);
    c+=mix(vec3(0.025,0.045,0.055),vec3(0.13,0.055,0.017),warmLighting)*exp(-dot(b,b)*10.0);
    gl_FragColor=vec4(c,1.0);
}
)GLSL";
constexpr const char* floorFS=R"GLSL(#version 120
uniform float time,warmLighting,referenceMode,shadowEnabled,openFloor;uniform sampler2D shadowTexture,solidShadowTexture;uniform mat4 lightMatrix;
varying vec3 world;
float lightVisibility(){
    if(shadowEnabled<0.5)return 1.0;
    vec4 clip=lightMatrix*vec4(world+vec3(0.0,0.025,0.0),1.0);vec3 q=clip.xyz/clip.w*0.5+0.5;
    if(q.x<0.0 || q.x>1.0 || q.y<0.0 || q.y>1.0 || q.z>1.0)return 1.0;
    float sum=0.0;for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){
        vec2 uv=q.xy+vec2(float(x),float(y))*0.0011;float d=texture2D(shadowTexture,uv).r,solid=texture2D(solidShadowTexture,uv).r;sum+=mix(step(q.z-0.00012,d),step(q.z-0.00012,solid),0.4);}
    return sum/9.0;
}
void main(){
    vec2 p=world.xz;float checker=mod(floor(p.x*2.0)+floor(p.y*2.0),2.0);
    if(referenceMode>0.5){vec2 wave=sin(p*1.9634954);float signal=wave.x*wave.y;float aa=max(fwidth(signal),0.001);
        float tile=smoothstep(-aa,aa,signal);float fade=exp(-dot(p,p)/1100.0);
        vec3 base=vec3(mix(0.71,0.92,tile));base*=mix(vec3(0.46,0.54,0.69),vec3(1.0),lightVisibility());
        gl_FragColor=vec4(mix(vec3(0.045),base,fade),1.0);return;}
    vec3 base=mix(vec3(0.22,0.34,0.39),vec3(0.29,0.42,0.46),checker);
    vec2 grid=abs(fract(p*0.5-0.005)-0.5);float line=1.0-smoothstep(0.478,0.494,max(grid.x,grid.y));
    base*=0.72+0.28*line;
    float a=sin(p.x*2.6+sin(p.y*3.1+time*0.8))*sin(p.y*2.8-sin(p.x*2.2-time*0.7));
    float b=sin(p.x*3.7+p.y*1.7-time*0.55)*sin(p.y*3.3-p.x+time*0.8);
    float caustic=pow(max(0.0,1.0-abs(a+b)*0.80),14.0);
    base+=mix(vec3(0.06,0.30,0.32),vec3(0.27,0.18,0.08),warmLighting)*caustic*0.65;
    float edge=min(6.0-abs(p.x),4.8-abs(p.y));
    if(openFloor>0.5)base=mix(vec3(0.035,0.065,0.10),base,exp(-dot(p,p)/1100.0));
    else base*=0.7+0.3*smoothstep(0.0,1.3,edge);
    gl_FragColor=vec4(base,1.0);
}
)GLSL";

// GPU cost knobs behind the Graphics presets. Defaults equal the original full-quality look.
struct Quality {
    float scale=1;                       // internal render resolution (the result is stretched to the window)
    bool shadows=true,shadowFluid=true;  // sun shadow map, and water inside it
    int shadowSide=2048,shadowInterval=1,shadowTaps=9; // map size, redraw every N physics steps, 1 or 9 filter taps
    int fluidDivisor=2,depthBlur=3,thicknessBlur=1;    // water surface buffers: size divisor and blur rounds
    bool bloom=true,foam=true;
    bool blobs=false;                    // blob shadows under moving objects (used when there is no shadow map)
    int key()const{return int(scale*100)+shadowSide*1000+fluidDivisor*100000000;}
};
struct Target {
    GLuint framebuffer=0,color=0,depth=0;
};
struct Renderer {
    API gl;
    bool available=false,failed=false,timerActive=false,referenceTargets=false;
    Quality quality;
    int width=0,height=0,fluidWidth=0,fluidHeight=0,outWidth=0,outHeight=0,requestW=0,requestH=0,qualityKey=0;
    Target scene,depth[2],thickness[2],composite,bloom[2],shadowMap;GLuint solidShadowDepth=0;
    bool shadowReady=false,sceneShadowTargets=false;int shadowSide=1024;uint64_t shadowRevision=~uint64_t(0);float lightMatrix[16]{};
    bool skipWater=false;float flowSeconds=0,barrelShift[3]{};
    GLuint sphereDepth=0,sphereThickness=0,sprayProgram=0,smooth=0,referenceFilter=0,surface=0,bright=0,post=0,floor=0,backdrop=0;
    GLuint ellipsoidDepth=0,ellipsoidThickness=0;
    VisualParticles visuals;
    std::array<GLuint,4> queries{};
    std::array<bool,4> pending{};
    unsigned queryIndex=0;
    double gpuMS=-1;
    GLuint shader(GLenum kind,const char* source) {
        GLuint id=gl.CreateShader(kind);require(id!=0,"Cannot allocate graphics shader.");
        gl.ShaderSource(id,1,&source,nullptr);gl.CompileShader(id);GLint ok=0;gl.GetShaderiv(id,CompileStatus,&ok);
        if(!ok){char message[4096]{};gl.GetShaderInfoLog(id,sizeof message,nullptr,message);gl.DeleteShader(id);throw std::runtime_error(std::string("Graphics shader: ")+message);}
        return id;
    }
    GLuint program(const char* vs,const char* fs) {
        GLuint v=shader(VertexShader,vs),f=0,p=0;
        try{f=shader(FragmentShader,fs);p=gl.CreateProgram();require(p!=0,"Cannot allocate graphics program.");
            gl.AttachShader(p,v);gl.AttachShader(p,f);
            gl.BindAttribLocation(p,1,"ellipsoid0");gl.BindAttribLocation(p,2,"ellipsoid1");gl.BindAttribLocation(p,3,"ellipsoid2");gl.BindAttribLocation(p,4,"particleInfo");gl.BindAttribLocation(p,5,"particleMotion");
            gl.LinkProgram(p);GLint ok=0;gl.GetProgramiv(p,LinkStatus,&ok);
            if(!ok){char message[4096]{};gl.GetProgramInfoLog(p,sizeof message,nullptr,message);throw std::runtime_error(std::string("Graphics program: ")+message);}
        }catch(...){gl.DeleteShader(v);if(f)gl.DeleteShader(f);if(p)gl.DeleteProgram(p);throw;}
        gl.DeleteShader(v);gl.DeleteShader(f);return p;
    }
    void initialize() {
        if(failed || available)return;
        try{
            require(gl.initialize(),"Driver lacks the OpenGL shader/framebuffer functions.");
            sphereDepth=program(sphereVS,depthFS);sphereThickness=program(sphereVS,thicknessFS);sprayProgram=program(sphereVS,sprayFS);
            smooth=program(screenVS,smoothFS);referenceFilter=program(screenVS,reconstructionFilterFS);surface=program(screenVS,surfaceFS);
            bright=program(screenVS,brightFS);post=program(screenVS,postFS);floor=program(floorVS,floorFS);backdrop=program(screenVS,backdropFS);
            visuals.initialize(gl);
            if(visuals.available){ellipsoidDepth=program(ellipsoidVS,ellipsoidDepthFS);ellipsoidThickness=program(ellipsoidVS,ellipsoidThicknessFS);}
            const char* extensions=(const char*)glGetString(GL_EXTENSIONS);
            if(gl.GenQueries && gl.DeleteQueries && gl.BeginQuery && gl.EndQuery && gl.GetQueryObjectiv && gl.GetQueryObjectui64v &&
                extensions && strstr(extensions,"GL_ARB_timer_query"))gl.GenQueries((GLsizei)queries.size(),queries.data());
            available=true;
            if(logFile){fprintf(logFile,"Surface renderer ready: %s / %s\n",glGetString(GL_RENDERER),glGetString(GL_VERSION));fflush(logFile);}
        }catch(const std::exception& e){disable(e.what());}
    }
    void disable(const char* reason) {
        if(logFile){fprintf(logFile,"Water renderer unavailable; particle fallback: %s\n",reason);fflush(logFile);}
        available=false;failed=true;if(gl.UseProgram)gl.UseProgram(0);if(gl.BindFramebuffer)gl.BindFramebuffer(Framebuffer,0);
        for(int i=0;i<16 && glGetError()!=GL_NO_ERROR;++i){}
    }
    void destroy(Target& t) {
        if(t.framebuffer)gl.DeleteFramebuffers(1,&t.framebuffer);
        if(t.color)glDeleteTextures(1,&t.color);if(t.depth)glDeleteTextures(1,&t.depth);t={};
    }
    GLuint texture(int w,int h,bool isDepth,bool hdr,bool precise=false) {
        GLuint id=0;glGenTextures(1,&id);glBindTexture(GL_TEXTURE_2D,id);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,isDepth?GL_NEAREST:GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,isDepth?GL_NEAREST:GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,ClampEdge);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,ClampEdge);
        glTexImage2D(GL_TEXTURE_2D,0,isDepth?Depth24:hdr?(precise?RGBA32F:RGBA16F):GL_RGBA8,w,h,0,isDepth?GL_DEPTH_COMPONENT:GL_RGBA,isDepth?GL_UNSIGNED_INT:GL_FLOAT,nullptr);
        return id;
    }
    void create(Target& t,int w,int h,bool hasDepth,bool hdr,bool precise=false) {
        t.color=texture(w,h,false,hdr,precise);if(hasDepth)t.depth=texture(w,h,true,false);
        gl.GenFramebuffers(1,&t.framebuffer);gl.BindFramebuffer(Framebuffer,t.framebuffer);
        gl.FramebufferTexture2D(Framebuffer,ColorAttachment,GL_TEXTURE_2D,t.color,0);
        if(hasDepth)gl.FramebufferTexture2D(Framebuffer,DepthAttachment,GL_TEXTURE_2D,t.depth,0);
        require(gl.CheckFramebufferStatus(Framebuffer)==FramebufferComplete,"Floating-point framebuffer is incomplete.");
    }
    void releaseTargets() {
        destroy(scene);for(auto& t:depth)destroy(t);for(auto& t:thickness)destroy(t);destroy(composite);for(auto& t:bloom)destroy(t);destroy(shadowMap);if(solidShadowDepth)glDeleteTextures(1,&solidShadowDepth);solidShadowDepth=0;shadowReady=false;
        width=height=0;
    }
    bool resize(int w,int h,bool reference=false,bool sceneShadows=false) {
        if(!available)return false;if(w==requestW && h==requestH && referenceTargets==reference && sceneShadowTargets==sceneShadows && qualityKey==quality.key())return true;
        try{
            releaseTargets();requestW=w;requestH=h;outWidth=w;outHeight=h;qualityKey=quality.key();
            int iw=std::max(1,int(float(w)*quality.scale+.5f)),ih=std::max(1,int(float(h)*quality.scale+.5f)),divisor=std::max(1,quality.fluidDivisor);
            width=iw;height=ih;referenceTargets=reference;sceneShadowTargets=sceneShadows;shadowSide=sceneShadows?quality.shadowSide:1024;
            fluidWidth=reference?iw:std::max(1,(iw+divisor-1)/divisor);fluidHeight=reference?ih:std::max(1,(ih+divisor-1)/divisor);
            create(scene,iw,ih,true,false);create(depth[0],fluidWidth,fluidHeight,true,true,true);create(depth[1],fluidWidth,fluidHeight,false,true,true);
            for(auto& t:thickness)create(t,fluidWidth,fluidHeight,false,true);create(composite,iw,ih,false,true);
            for(auto& t:bloom)create(t,std::max(1,iw/4),std::max(1,ih/4),false,true);
            if(reference || sceneShadows){create(shadowMap,shadowSide,shadowSide,true,false);solidShadowDepth=texture(shadowSide,shadowSide,true,false);}
            gl.BindFramebuffer(Framebuffer,0);glBindTexture(GL_TEXTURE_2D,0);
            require(glGetError()==GL_NO_ERROR,"Driver rejected fluid render targets.");return true;
        }catch(const std::exception& e){releaseTargets();disable(e.what());return false;}
    }
    void uniform(GLuint p,const char* name,float value){gl.Uniform1f(gl.GetUniformLocation(p,name),value);}
    void pair(GLuint p,const char* name,float x,float y){gl.Uniform2f(gl.GetUniformLocation(p,name),x,y);}
    void bind(GLuint p,const char* name,GLuint tex,int unit){
        gl.ActiveTexture(Texture0+unit);glBindTexture(GL_TEXTURE_2D,tex);gl.Uniform1i(gl.GetUniformLocation(p,name),unit);
    }
    void quad() {
        glBegin(GL_QUADS);glTexCoord2f(0,0);glVertex2f(-1,-1);glTexCoord2f(1,0);glVertex2f(1,-1);
        glTexCoord2f(1,1);glVertex2f(1,1);glTexCoord2f(0,1);glVertex2f(-1,1);glEnd();
    }
    void fullscreen(GLuint p,Target& target,int w,int h) {
        gl.BindFramebuffer(Framebuffer,target.framebuffer);glViewport(0,0,w,h);gl.UseProgram(p);
        glDisable(GL_DEPTH_TEST);glDisable(GL_LIGHTING);glDisable(GL_BLEND);glDisable(GL_ALPHA_TEST);
    }
    void blur(Target (&targets)[2],bool bilateral,int rounds,int w,int h,float scale=1) {
        for(int i=0;i<rounds*2;++i){
            int src=i%2,dst=1-src;fullscreen(smooth,targets[dst],w,h);
            bind(smooth,"source",targets[src].color,0);pair(smooth,"direction",i%2?0:scale/w,i%2?scale/h:0);
            uniform(smooth,"depthFilter",bilateral?1.0f:0.0f);quad();
        }
    }
    void beginTimer() {
        timerActive=false;if(!queries[0])return;
        for(size_t i=0;i<queries.size();++i)if(pending[i]){
            GLint ready=0;gl.GetQueryObjectiv(queries[i],QueryAvailable,&ready);
            if(ready){unsigned long long ns=0;gl.GetQueryObjectui64v(queries[i],QueryResult,&ns);gpuMS=double(ns)/1e6;pending[i]=false;}
        }
        queryIndex=(queryIndex+1)%(unsigned)queries.size();if(!pending[queryIndex]){gl.BeginQuery(TimeElapsed,queries[queryIndex]);timerActive=true;}
    }
    void endTimer(){if(timerActive){gl.EndQuery(TimeElapsed);pending[queryIndex]=true;timerActive=false;}}
    bool beginScene(int w,int h,bool reference=false,bool sceneShadows=false) {
        if(!resize(w,h,reference,sceneShadows))return false;beginTimer();
        gl.BindFramebuffer(Framebuffer,scene.framebuffer);glViewport(0,0,width,height);gl.ActiveTexture(Texture0);gl.UseProgram(0);
        glDisable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,0);glClearColor(0.035f,0.058f,0.09f,1);
        glDepthMask(GL_TRUE);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);return true;
    }
    void shadowUniforms(GLuint program,int unit){
        uniform(program,"shadowEnabled",shadowReady?1.0f:0.0f);bind(program,"shadowTexture",shadowMap.depth,unit);
        bind(program,"solidShadowTexture",solidShadowDepth,unit+1);
        gl.UniformMatrix4fv(gl.GetUniformLocation(program,"lightMatrix"),1,GL_FALSE,lightMatrix);
    }
    void floorMaterial(float time,bool warm,bool reference=false,bool open=false){if(available){gl.UseProgram(floor);uniform(floor,"time",time);uniform(floor,"warmLighting",warm?1.0f:0.0f);uniform(floor,"referenceMode",reference?1.0f:0.0f);uniform(floor,"openFloor",open?1.0f:0.0f);shadowUniforms(floor,0);}}
    void background(bool warm,bool reference=false){if(available){gl.UseProgram(backdrop);uniform(backdrop,"warmLighting",warm?1.0f:0.0f);uniform(backdrop,"referenceMode",reference?1.0f:0.0f);quad();gl.UseProgram(0);}}
    void fixed(){if(available)gl.UseProgram(0);}
    template<class ParticleType> void spheres(const ParticleType* particles,unsigned count,bool sprayOnly=false,bool all=false) {
        glBegin(GL_QUADS);
        for(unsigned i=0;i<count;++i){const auto& p=particles[i];
            if(!all && (p.density<620.0f)!=sprayOnly)continue;
            glColor3f(std::min(1.0f,p.velocity.magnitude()/12.0f),std::clamp(p.frost,0.f,1.f),std::clamp(p.visualScale,.05f,1.f));glNormal3fv(&p.velocity.x);
            for(auto st:{std::pair<float,float>{-1.0f,-1.0f},{1.0f,-1.0f},{1.0f,1.0f},{-1.0f,1.0f}}){glTexCoord3f(st.first,st.second,p.visualStretch);glVertex3fv(&p.position.x);}}
        glEnd();
    }
    template<class ParticleType> void spray(const ParticleType* particles,unsigned count){
        gl.UseProgram(sprayProgram);uniform(sprayProgram,"radius",0.105f);
        glEnable(GL_DEPTH_TEST);glDisable(GL_BLEND);glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);
        spheres(particles,count,true);gl.UseProgram(0);
    }
    template<class ParticleType> void prepare(const ParticleType* particles,unsigned count,uint64_t revision){visuals.prepare(particles,count,revision);}
    void ellipsoids(GLuint program,const float* projection,bool includeSpray){
        gl.UseProgram(program);pair(program,"resolution",float(fluidWidth),float(fluidHeight));
        pair(program,"invProjection",1.0f/projection[0],1.0f/projection[5]);uniform(program,"pointScale",fluidHeight*projection[5]);
        uniform(program,"orthographic",fabsf(projection[15])>0.5f?1.0f:0.0f);
        uniform(program,"includeSpray",includeSpray?1.0f:0.0f);uniform(program,"flowSeconds",flowSeconds);gl.Uniform3f(gl.GetUniformLocation(program,"barrelShift"),barrelShift[0],barrelShift[1],barrelShift[2]);visuals.draw();
    }
    bool beginShadow(uint64_t key,bool legacy=false,float anchorX=0,float anchorZ=0){
        if(!shadowMap.framebuffer || (shadowReady && shadowRevision==key))return false;
        shadowRevision=key;gl.BindFramebuffer(Framebuffer,shadowMap.framebuffer);glViewport(0,0,shadowSide,shadowSide);gl.UseProgram(0);
        glDisable(GL_LIGHTING);glDisable(GL_BLEND);glDisable(GL_TEXTURE_2D);glEnable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);
        glClear(GL_DEPTH_BUFFER_BIT);glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
        glMatrixMode(GL_PROJECTION);glLoadIdentity();if(legacy)glOrtho(-35,35,-35,35,1,150);else gluPerspective(68,1,1,80);
        glMatrixMode(GL_MODELVIEW);glLoadIdentity();if(legacy)gluLookAt(anchorX-25,50,anchorZ-15,anchorX,0,anchorZ,0,1,0);else gluLookAt(-8,18,11,0,1,0,0,1,0);
        float projection[16],view[16];glGetFloatv(GL_PROJECTION_MATRIX,projection);glGetFloatv(GL_MODELVIEW_MATRIX,view);
        for(int col=0;col<4;++col)for(int row=0;row<4;++row){float sum=0;for(int k=0;k<4;++k)sum+=projection[k*4+row]*view[col*4+k];lightMatrix[col*4+row]=sum;}
        return true;
    }
    // `extraOccluders` draws more casters after the solid-only copy, so they shade like the water does (lighter than solids).
    template<class ParticleType> void endShadow(const ParticleType* particles,unsigned count,void (*extraOccluders)()=nullptr){
        float projection[16];glGetFloatv(GL_PROJECTION_MATRIX,projection);
        // Preserve solid-only depth before the water pass adds its occluders.
        gl.ActiveTexture(Texture0);glBindTexture(GL_TEXTURE_2D,solidShadowDepth);
        glCopyTexSubImage2D(GL_TEXTURE_2D,0,0,0,0,0,shadowSide,shadowSide);glBindTexture(GL_TEXTURE_2D,0);
        if(!quality.shadowFluid){}
        else if(visuals.available){int fw=fluidWidth,fh=fluidHeight;fluidWidth=fluidHeight=shadowSide;ellipsoids(ellipsoidDepth,projection,true);fluidWidth=fw;fluidHeight=fh;}
        else{gl.UseProgram(sphereDepth);uniform(sphereDepth,"radius",0.20f);spheres(particles,count,false,true);}
        if(extraOccluders && quality.shadowFluid){gl.UseProgram(0);gl.ActiveTexture(Texture0);glDisable(GL_LIGHTING);glDisable(GL_BLEND);glDisable(GL_TEXTURE_2D);glDisable(GL_CULL_FACE);
            glEnable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);extraOccluders();}
        gl.UseProgram(0);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);shadowReady=true;
        gl.BindFramebuffer(Framebuffer,scene.framebuffer);glViewport(0,0,width,height);
    }
    template<class ParticleType> void finish(const ParticleType* particles,unsigned count,bool fluid,bool foam,bool warm,bool glow,bool reference,int outX,int outY,bool reconstructSpray=false,void (*viewModel)(int,int,int)=nullptr) {
        float projection[16],view[16];glGetFloatv(GL_PROJECTION_MATRIX,projection);glGetFloatv(GL_MODELVIEW_MATRIX,view);
        GLuint source=scene.color;
        if(fluid){
            gl.BindFramebuffer(Framebuffer,depth[0].framebuffer);glViewport(0,0,fluidWidth,fluidHeight);glClearColor(0,0,0,0);
            glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);glEnable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);glDisable(GL_ALPHA_TEST);glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);
            if(skipWater){}
            else if(visuals.available)ellipsoids(ellipsoidDepth,projection,reference || reconstructSpray);
            else{gl.UseProgram(sphereDepth);uniform(sphereDepth,"radius",0.23f);spheres(particles,count,false,reference || reconstructSpray);}
            gl.BindFramebuffer(Framebuffer,thickness[0].framebuffer);glClear(GL_COLOR_BUFFER_BIT);glDisable(GL_DEPTH_TEST);
            glEnable(GL_BLEND);glBlendFunc(GL_ONE,GL_ONE);
            if(skipWater){}
            else if(visuals.available){gl.UseProgram(ellipsoidThickness);bind(ellipsoidThickness,"sceneDepth",scene.depth,0);ellipsoids(ellipsoidThickness,projection,reference || reconstructSpray);}
            else{gl.UseProgram(sphereThickness);uniform(sphereThickness,"radius",0.23f);pair(sphereThickness,"resolution",float(fluidWidth),float(fluidHeight));
                uniform(sphereThickness,"orthographic",fabsf(projection[15])>0.5f?1.0f:0.0f);
                bind(sphereThickness,"sceneDepth",scene.depth,0);spheres(particles,count,false,reference || reconstructSpray);}
            glDisable(GL_BLEND);
            if(skipWater){}
            else if(reference){for(int i=0;i<4;++i){int sourceIndex=i%2;fullscreen(referenceFilter,depth[1-sourceIndex],fluidWidth,fluidHeight);bind(referenceFilter,"source",depth[sourceIndex].color,0);
                pair(referenceFilter,"texel",1.0f/fluidWidth,1.0f/fluidHeight);uniform(referenceFilter,"projectionScale",fluidHeight*projection[5]);
                uniform(referenceFilter,"orthographic",fabsf(projection[15])>0.5f?1.0f:0.0f);quad();}}
            else blur(depth,true,quality.depthBlur,fluidWidth,fluidHeight,1.0f);
            if(!skipWater)blur(thickness,false,quality.thicknessBlur,fluidWidth,fluidHeight,1.0f);
            fullscreen(surface,composite,width,height);
            bind(surface,"surfaceDepth",depth[0].color,0);bind(surface,"thickness",thickness[0].color,1);
            bind(surface,"sceneColor",scene.color,2);bind(surface,"sceneDepth",scene.depth,3);
            pair(surface,"texel",1.0f/fluidWidth,1.0f/fluidHeight);pair(surface,"invProjection",1.0f/projection[0],1.0f/projection[5]);
            uniform(surface,"orthographic",fabsf(projection[15])>0.5f?1.0f:0.0f);
            float inverseRotation[9]={view[0],view[4],view[8],view[1],view[5],view[9],view[2],view[6],view[10]};
            gl.UniformMatrix3fv(gl.GetUniformLocation(surface,"cameraWorld"),1,GL_FALSE,inverseRotation);
            float camera[3]={-(view[0]*view[12]+view[1]*view[13]+view[2]*view[14]),-(view[4]*view[12]+view[5]*view[13]+view[6]*view[14]),-(view[8]*view[12]+view[9]*view[13]+view[10]*view[14])};
            gl.Uniform3f(gl.GetUniformLocation(surface,"cameraOrigin"),camera[0],camera[1],camera[2]);shadowUniforms(surface,4);
            uniform(surface,"foamEnabled",foam?1.0f:0.0f);uniform(surface,"warmLighting",warm?1.0f:0.0f);uniform(surface,"opaqueStyle",reference?1.0f:0.0f);quad();source=composite.color;
        }
        if(glow){
            fullscreen(bright,bloom[0],std::max(1,width/4),std::max(1,height/4));bind(bright,"source",source,0);quad();
            blur(bloom,false,2,std::max(1,width/4),std::max(1,height/4),1.0f);
        }
        if(viewModel){gl.BindFramebuffer(Framebuffer,fluid?composite.framebuffer:scene.framebuffer);
            if(fluid)gl.FramebufferTexture2D(Framebuffer,DepthAttachment,GL_TEXTURE_2D,scene.depth,0);
            gl.UseProgram(0);gl.ActiveTexture(Texture0);glDisable(GL_TEXTURE_2D);glDisable(GL_BLEND);viewModel(width,height,0);
            if(fluid)gl.FramebufferTexture2D(Framebuffer,DepthAttachment,GL_TEXTURE_2D,0,0);}
        gl.BindFramebuffer(Framebuffer,0);glViewport(outX,outY,outWidth,outHeight);gl.UseProgram(post);
        glDisable(GL_DEPTH_TEST);glDisable(GL_BLEND);glDisable(GL_LIGHTING);glDisable(GL_ALPHA_TEST);
        bind(post,"source",source,0);bind(post,"bloom",bloom[0].color,1);bind(post,"weaponDepth",scene.depth,2);uniform(post,"hasWeapon",viewModel?1.f:0.f);
        uniform(post,"bloomEnabled",glow?1.0f:0.0f);uniform(post,"sourceIsLinear",fluid?1.0f:0.0f);
        uniform(post,"pixelated",quality.scale<.5f?1.f:0.f);pair(post,"sourceResolution",float(width),float(height));quad();
        gl.UseProgram(0);
        for(int i=5;i>=0;--i){gl.ActiveTexture(Texture0+i);glBindTexture(GL_TEXTURE_2D,0);glDisable(GL_TEXTURE_2D);}
        glDepthMask(GL_TRUE);endTimer();
    }
    void shutdown() {
        if(!gl.DeleteProgram)return;
        if(timerActive)endTimer();releaseTargets();visuals.shutdown();
        for(GLuint p:{sphereDepth,sphereThickness,sprayProgram,smooth,referenceFilter,surface,bright,post,floor,backdrop,ellipsoidDepth,ellipsoidThickness})if(p)gl.DeleteProgram(p);
        if(queries[0] && gl.DeleteQueries)gl.DeleteQueries((GLsizei)queries.size(),queries.data());
        queries.fill(0);available=false;
    }
};
} // namespace water
