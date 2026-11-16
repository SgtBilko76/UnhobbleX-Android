// Render-only particle reconstruction. A GPU spatial hash supplies local means
// and covariance ellipsoids. Neither these positions nor these axes go back to
// the CPU PhysX solver. The implementation is independent of FleX's SDK code.
constexpr const char* visualCommon=R"GLSL(#version 430
layout(local_size_x=64) in;
struct InputParticle{vec4 position;vec4 velocity;vec4 extra;};
struct VisualParticle{vec4 center;vec4 axis0;vec4 axis1;vec4 axis2;vec4 info;vec4 motion;};
layout(std430,binding=0) readonly buffer Input{InputParticle source[];};
layout(std430,binding=1) buffer Heads{uint heads[];};
layout(std430,binding=2) buffer Links{uint links[];};
layout(std430,binding=3) buffer Output{VisualParticle visual[];};
uniform int particleCount;
const float cellSize=0.50;
ivec3 cellFor(vec3 p){return ivec3(floor(p/cellSize));}
uint bucket(ivec3 p){uvec3 v=uvec3(p);return ((v.x*73856093u)^(v.y*19349663u)^(v.z*83492791u))&65535u;}
)GLSL";
constexpr const char* visualClear=R"GLSL(
void main(){uint i=gl_GlobalInvocationID.x;if(i<65536u)heads[i]=0xffffffffu;}
)GLSL";
constexpr const char* visualBuild=R"GLSL(
void main(){uint i=gl_GlobalInvocationID.x;if(i>=uint(particleCount))return;
    uint b=bucket(cellFor(source[i].position.xyz));links[i]=atomicExchange(heads[b],i);}
)GLSL";
constexpr const char* visualReconstruct=R"GLSL(
void main(){
    uint i=gl_GlobalInvocationID.x;if(i>=uint(particleCount))return;
    vec3 p=source[i].position.xyz;ivec3 origin=cellFor(p);
    vec3 mean=vec3(0.0);mat3 moment=mat3(0.0);float weight=0.0;int neighbors=0;
    for(int z=-1;z<=1;++z)for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){
        ivec3 cell=origin+ivec3(x,y,z);uint j=heads[bucket(cell)];int traversed=0;
        while(j!=0xffffffffu && traversed<512){
            if(all(equal(cellFor(source[j].position.xyz),cell))){
                vec3 d=source[j].position.xyz-p;float r2=dot(d,d)/(cellSize*cellSize);
                if(r2<1.0){float w=pow(1.0-r2,3.0);mean+=d*w;moment+=outerProduct(d,d)*w;weight+=w;++neighbors;}
            }
            j=links[j];++traversed;
        }
    }
    mean/=max(weight,0.0001);
    mat3 covariance=moment/max(weight,0.0001)-outerProduct(mean,mean)+mat3(0.00001);
    // Fast water spreads along its motion, so layers of a stream overlap instead of showing as discs.
    vec3 flow=source[i].velocity.xyz;float speed=length(flow),streak=smoothstep(2.0,7.0,speed);
    if(streak>0.0){vec3 along=flow/speed;float reach=speed*0.03;covariance+=outerProduct(along,along)*reach*reach*streak;}
    mat3 basis=mat3(1.0);
    for(int iteration=0;iteration<8;++iteration){
        int a=0,b=1;
        if(abs(covariance[0][2])>abs(covariance[a][b])){a=0;b=2;}
        if(abs(covariance[1][2])>abs(covariance[a][b])){a=1;b=2;}
        if(abs(covariance[a][b])<0.0000001)break;
        float angle=0.5*atan(2.0*covariance[a][b],covariance[b][b]-covariance[a][a]);
        float c=cos(angle),s=sin(angle);mat3 rotation=mat3(1.0);
        rotation[a][a]=c;rotation[b][b]=c;rotation[b][a]=s;rotation[a][b]=-s;
        covariance=transpose(rotation)*covariance*rotation;basis=basis*rotation;
    }
    vec3 sigma=sqrt(max(vec3(covariance[0][0],covariance[1][1],covariance[2][2]),vec3(0.00001)));
    float geometricMean=pow(max(sigma.x*sigma.y*sigma.z,0.000001),1.0/3.0);
    vec3 scale=clamp(sigma/geometricMean,vec3(mix(0.50,0.45,streak)),vec3(mix(1.65,3.20,streak)));
    float connected=smoothstep(4.0,13.0,float(neighbors));
    float radius=mix(0.10,0.20,connected)*clamp(source[i].extra.x,0.05,1.0);scale=mix(vec3(1.0),scale,max(connected,streak));
    // Stretching trades width for length, so fast water keeps its volume.
    scale=min(scale/pow(scale.x*scale.y*scale.z,streak/3.0),vec3(3.20));
    float stretch=clamp(source[i].extra.y,0.0,1.0);vec3 velocity=source[i].velocity.xyz;
    if(stretch>0.0 && dot(velocity,velocity)>0.0001){vec3 axis=normalize(velocity),helper=abs(axis.y)<.9?vec3(0,1,0):vec3(1,0,0);
        vec3 side=normalize(cross(axis,helper));basis=mat3(axis,side,cross(axis,side));scale=mix(vec3(1.0),vec3(3.0,.58,.58),stretch);}
    vec3 displacement=mean*0.60*connected;
    if(length(displacement)>0.070)displacement*=0.070/length(displacement);
    visual[i].center=vec4(p+displacement,1.0);
    visual[i].axis0=vec4(basis[0]*scale.x*radius,source[i].velocity.w);
    visual[i].axis1=vec4(basis[1]*scale.y*radius,0.0);
    visual[i].axis2=vec4(basis[2]*scale.z*radius,0.0);
    visual[i].info=vec4(min(length(source[i].velocity.xyz)/12.0,1.0),float(neighbors),source[i].position.w,connected);
    visual[i].motion=vec4(flow*streak,source[i].extra.z);
}
)GLSL";

constexpr const char* ellipsoidVS=R"GLSL(#version 120
attribute vec4 ellipsoid0,ellipsoid1,ellipsoid2,particleInfo,particleMotion;
uniform float pointScale,orthographic,flowSeconds;uniform vec3 barrelShift;
varying vec3 eyeCenter,row0,row1,row2;
varying float speed,density,frost;
void main(){
    vec4 p=gl_ModelViewMatrix*vec4(gl_Vertex.xyz+particleMotion.xyz*flowSeconds+barrelShift*particleMotion.w,1.0);eyeCenter=p.xyz;speed=particleInfo.x;density=particleInfo.z;frost=ellipsoid0.w;
    vec3 a=mat3(gl_ModelViewMatrix)*ellipsoid0.xyz,b=mat3(gl_ModelViewMatrix)*ellipsoid1.xyz,c=mat3(gl_ModelViewMatrix)*ellipsoid2.xyz;
    row0=a/max(dot(a,a),0.000001);row1=b/max(dot(b,b),0.000001);row2=c/max(dot(c,c),0.000001);
    float radius=max(length(a),max(length(b),length(c)));
    gl_Position=gl_ProjectionMatrix*p;gl_PointSize=max(1.0,radius*pointScale/(orthographic>0.5?1.0:max(-p.z,0.01))*1.30);
}
)GLSL";
constexpr const char* ellipsoidDepthFS=R"GLSL(#version 120
uniform vec2 resolution,invProjection;uniform float includeSpray,orthographic;
varying vec3 eyeCenter,row0,row1,row2;varying float speed,density,frost;
void main(){
    if(includeSpray<0.5 && density<620.0)discard;
    vec2 xy=(gl_FragCoord.xy/resolution*2.0-1.0)*invProjection;
    vec3 origin=orthographic>0.5?vec3(xy,0.0):vec3(0.0);
    vec3 ray=orthographic>0.5?vec3(0.0,0.0,-1.0):normalize(vec3(xy,-1.0));
    vec3 o=vec3(dot(row0,origin-eyeCenter),dot(row1,origin-eyeCenter),dot(row2,origin-eyeCenter));
    vec3 d=vec3(dot(row0,ray),dot(row1,ray),dot(row2,ray));
    float a=dot(d,d),b=dot(o,d),c=dot(o,o)-1.0,disc=b*b-a*c;if(disc<0.0)discard;
    float t=(-b-sqrt(disc))/a;if(t<=0.0)discard;vec3 p=origin+ray*t;
    vec4 clip=gl_ProjectionMatrix*vec4(p,1.0);gl_FragDepth=clip.z/clip.w*0.5+0.5;
    gl_FragColor=vec4(-p.z,speed,frost,1.0);
}
)GLSL";
constexpr const char* ellipsoidThicknessFS=R"GLSL(#version 120
uniform vec2 resolution,invProjection;uniform sampler2D sceneDepth;uniform float includeSpray,orthographic;
varying vec3 eyeCenter,row0,row1,row2;varying float speed,density,frost;
void main(){
    if(includeSpray<0.5 && density<620.0)discard;
    vec2 uv=gl_FragCoord.xy/resolution;vec2 xy=(uv*2.0-1.0)*invProjection;
    vec3 origin=orthographic>0.5?vec3(xy,0.0):vec3(0.0);
    vec3 ray=orthographic>0.5?vec3(0.0,0.0,-1.0):normalize(vec3(xy,-1.0));
    vec3 o=vec3(dot(row0,origin-eyeCenter),dot(row1,origin-eyeCenter),dot(row2,origin-eyeCenter));
    vec3 d=vec3(dot(row0,ray),dot(row1,ray),dot(row2,ray));
    float a=dot(d,d),b=dot(o,d),c=dot(o,o)-1.0,disc=b*b-a*c;if(disc<0.0)discard;
    float nearT=(-b-sqrt(disc))/a,farT=(-b+sqrt(disc))/a;if(nearT<=0.0)discard;
    float z=texture2D(sceneDepth,uv).r;float background=orthographic>0.5?0.1+z*179.9:36.0/(180.1-(2.0*z-1.0)*179.9);
    float front=-origin.z-ray.z*nearT;if(front>background)discard;
    float t=max(0.0,min(-ray.z*(farT-nearT),background-front));gl_FragColor=vec4(t,t*speed,t*frost,1.0);
}
)GLSL";

struct VisualParticles {
    static constexpr GLenum Storage=0x90D2,Array=0x8892,StreamDraw=0x88E0,DynamicDraw=0x88E8,Compute=0x91B9;
    struct Input{float p[4],v[4],extra[4];};
    struct Record{float center[4],axis[3][4],info[4],motion[4];};
    static_assert(sizeof(Record)==96,"GPU particle layout");
    API* api=nullptr;bool available=false;GLuint clear=0,build=0,reconstruct=0;
    std::array<GLuint,4> buffers{};std::vector<Input> upload;
    uint64_t revision=~uint64_t(0);unsigned count=0,capacity=0;
    GLuint compile(const char* body){
        std::string source=std::string(visualCommon)+body;const char* text=source.c_str();
        GLuint shader=api->CreateShader(Compute),program=0;require(shader!=0,"Cannot allocate visual compute shader.");
        api->ShaderSource(shader,1,&text,nullptr);api->CompileShader(shader);GLint ok=0;api->GetShaderiv(shader,CompileStatus,&ok);
        if(!ok){char log[4096]{};api->GetShaderInfoLog(shader,sizeof log,nullptr,log);api->DeleteShader(shader);throw std::runtime_error(std::string("Visual compute: ")+log);}
        program=api->CreateProgram();api->AttachShader(program,shader);api->LinkProgram(program);api->DeleteShader(shader);
        api->GetProgramiv(program,LinkStatus,&ok);if(!ok){char log[4096]{};api->GetProgramInfoLog(program,sizeof log,nullptr,log);api->DeleteProgram(program);throw std::runtime_error(std::string("Visual compute link: ")+log);}
        return program;
    }
    void initialize(API& gl){
        api=&gl;const char* extensions=(const char*)glGetString(GL_EXTENSIONS);
        if(!extensions || !strstr(extensions,"GL_ARB_compute_shader") || !strstr(extensions,"GL_ARB_shader_storage_buffer_object") ||
            !gl.GenBuffers || !gl.DeleteBuffers || !gl.BindBuffer || !gl.BufferData || !gl.BindBufferBase || !gl.DispatchCompute || !gl.MemoryBarrier ||
            !gl.EnableVertexAttribArray || !gl.DisableVertexAttribArray || !gl.VertexAttribPointer)return;
        try{clear=compile(visualClear);build=compile(visualBuild);reconstruct=compile(visualReconstruct);gl.GenBuffers(4,buffers.data());
            gl.BindBuffer(Storage,buffers[1]);gl.BufferData(Storage,65536*sizeof(unsigned),nullptr,DynamicDraw);gl.BindBuffer(Storage,0);available=true;
            if(logFile){fprintf(logFile,"Render-only GPU position smoothing / covariance ellipsoids ready.\n");fflush(logFile);}
        }catch(const std::exception& e){if(logFile)fprintf(logFile,"Visual ellipsoid fallback: %s\n",e.what());shutdown();}
    }
    template<class ParticleType> void prepare(const ParticleType* particles,unsigned n,uint64_t key){
        if(!available || (count==n && revision==key))return;count=n;revision=key;if(!n)return;
        upload.resize(n);for(unsigned i=0;i<n;++i){const auto& p=particles[i];upload[i]={{p.position.x,p.position.y,p.position.z,p.density},{p.velocity.x,p.velocity.y,p.velocity.z,p.frost},{p.visualScale,p.visualStretch,p.visualFollow,0}};}
        api->BindBuffer(Storage,buffers[0]);api->BufferData(Storage,std::ptrdiff_t(n)*sizeof(Input),upload.data(),StreamDraw);
        if(n>capacity){capacity=n;api->BindBuffer(Storage,buffers[2]);api->BufferData(Storage,std::ptrdiff_t(n)*sizeof(unsigned),nullptr,DynamicDraw);
            api->BindBuffer(Storage,buffers[3]);api->BufferData(Storage,std::ptrdiff_t(n)*sizeof(Record),nullptr,DynamicDraw);}
        for(unsigned i=0;i<4;++i)api->BindBufferBase(Storage,i,buffers[i]);
        api->UseProgram(clear);api->DispatchCompute(1024,1,1);api->MemoryBarrier(0x2000);
        for(GLuint program:{build,reconstruct}){api->UseProgram(program);api->Uniform1i(api->GetUniformLocation(program,"particleCount"),int(n));
            api->DispatchCompute((n+63)/64,1,1);api->MemoryBarrier(0x2000|0x0001);}
        api->UseProgram(0);for(unsigned i=0;i<4;++i)api->BindBufferBase(Storage,i,0);api->BindBuffer(Storage,0);
    }
    void draw(){
        if(!available || !count)return;
        api->BindBuffer(Array,buffers[3]);glEnableClientState(GL_VERTEX_ARRAY);glVertexPointer(4,GL_FLOAT,sizeof(Record),nullptr);
        for(unsigned i=1;i<=5;++i){api->EnableVertexAttribArray(i);api->VertexAttribPointer(i,4,GL_FLOAT,GL_FALSE,sizeof(Record),(const void*)(size_t(i)*16));}
        glEnable(0x8642);glDrawArrays(GL_POINTS,0,(GLsizei)count);glDisable(0x8642);
        for(unsigned i=1;i<=5;++i)api->DisableVertexAttribArray(i);glDisableClientState(GL_VERTEX_ARRAY);api->BindBuffer(Array,0);
    }
    template<class ParticleType> void validate(const ParticleType* particles){
        if(!available || !count || !api->GetBufferSubData)return;std::vector<Record> records(count);
        api->BindBuffer(Storage,buffers[3]);api->GetBufferSubData(Storage,0,std::ptrdiff_t(count)*sizeof(Record),records.data());api->BindBuffer(Storage,0);
        unsigned connected=0;
        for(unsigned i=0;i<count;++i){const auto& r=records[i];
            float dx=r.center[0]-particles[i].position.x,dy=r.center[1]-particles[i].position.y,dz=r.center[2]-particles[i].position.z;
            require(std::isfinite(dx) && std::isfinite(dy) && std::isfinite(dz) && dx*dx+dy*dy+dz*dz<0.071f*0.071f,"Invalid render-only smoothed position.");
            for(int a=0;a<3;++a){float x=r.axis[a][0],y=r.axis[a][1],z=r.axis[a][2],length2=x*x+y*y+z*z;
                require(std::isfinite(length2) && length2>0.002f*0.002f && length2<0.70f*0.70f,"Invalid covariance ellipsoid.");}
            require(std::isfinite(r.info[1]) && r.info[1]>=1 && r.info[1]<=count,"Invalid visual neighbor count.");if(r.info[1]>=13)++connected;
        }
        require(connected>0,"No connected particles were reconstructed.");
        if(logFile)fprintf(logFile,"Validated %u render ellipsoids (%u connected), finite bounded positions/axes.\n",count,connected);
    }
    void shutdown(){
        if(!api)return;for(GLuint program:{clear,build,reconstruct})if(program)api->DeleteProgram(program);
        if(buffers[0] && api->DeleteBuffers)api->DeleteBuffers(4,buffers.data());buffers.fill(0);clear=build=reconstruct=0;available=false;
    }
};
