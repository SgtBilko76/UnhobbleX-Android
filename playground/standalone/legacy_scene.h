// Original 2014 BGE arena, converted by import_legacy.py. Geometry is immutable;
// SDK poses and cloth output are copied before the renderer reads them.
struct LegacyScene {
    struct Material {std::string name;float color[3],emission,specular;unsigned texture;float scale[2];};
    struct Triangle {PhU32 index[3],material;float normals[9],uv[6];};
    struct Object {
        std::string name;unsigned kind=0,group=0;float mass=1,friction=.5f,restitution=.1f;
        PhMat34 pose;PhVec3 half;std::vector<PhVec3> vertices;std::vector<Triangle> triangles;std::vector<PhU32> pins;
        GLuint display=0,shadow=0;PhConvexMesh* convex=nullptr;PhTriangleMesh* collision=nullptr;PhClothMesh* clothMesh=nullptr;
    };
    std::vector<Material> materials;std::vector<Object> objects;std::vector<std::string> textureFiles;std::vector<GLuint> textures;
    std::string folder="../../assets/minigame/arena/";float anisotropy=8;
    bool loaded=false;
    void load(){
        if(loaded)return;std::ifstream file(folder+"arena.uxb",std::ios::binary);
        require(bool(file),"Mini-game arena missing at assets/minigame/arena/arena.uxb. Restore that file in a source checkout, or extract and run the latest complete UnhobbleX package.");
        auto read=[&](void* p,size_t n){require(n<16000000 && bool(file.read((char*)p,n)),"Truncated legacy arena package.");};
        auto u=[&](){unsigned n;read(&n,4);return n;};
        auto string=[&](){unsigned n=u();require(n<1024,"Invalid arena name.");std::string s(n,' ');read(&s[0],n);return s;};
        char magic[8];read(magic,8);require(!memcmp(magic,"UXBGE02\0",8),"Unsupported arena package.");unsigned nm=u(),no=u(),nt=u();
        require(nm<128 && no<2048 && nt<32,"Invalid arena counts.");
        for(unsigned i=0;i<nt;++i)textureFiles.push_back(string());
        materials.resize(nm);for(auto& m:materials){m.name=string();read(m.color,12);read(&m.emission,4);read(&m.specular,4);m.texture=u();read(m.scale,8);require(m.texture<=nt,"Invalid arena texture.");}
        objects.resize(no);for(auto& o:objects){o.name=string();o.kind=u();o.group=u();read(&o.mass,4);read(&o.friction,4);read(&o.restitution,4);
            float r[9];read(r,36);o.pose.M.setRowMajor(r);read(&o.pose.t.x,12);read(&o.half.x,12);
            unsigned nv=u();require(nv>0 && nv<100000,"Invalid arena vertex count.");o.vertices.resize(nv);read(o.vertices.data(),nv*sizeof(PhVec3));
            unsigned n=u();require(n<200000,"Invalid arena triangle count.");o.triangles.resize(n);read(o.triangles.data(),n*sizeof(Triangle));
            for(const auto& t:o.triangles){require(t.material<nm,"Invalid arena material.");for(auto index:t.index)require(index<nv,"Invalid arena index.");}
            n=u();require(n<100,"Invalid arena attachment count.");o.pins.resize(n);if(n)read(o.pins.data(),n*4);
        }
        // The sky sphere's U runs 0..1.25 around the horizon; two seamless repeats cover it all.
        for(auto& o:objects)if(o.name=="skydome")for(auto& t:o.triangles)for(int c=0;c<3;++c)t.uv[c*2]*=1.6f;
        // Match the two back-wall panels behind the water demos to the other
        // grass-covered walls, without changing the source Blender asset.
        unsigned grass=unsigned(materials.size());for(unsigned i=0;i<materials.size();++i)if(materials[i].name=="Material.001"){grass=i;break;}
        if(grass<materials.size())for(auto& o:objects)if(o.name=="Ground.009" || o.name=="Ground.015")for(auto& t:o.triangles)t.material=grass;
        // Keep the imported geometry and lighting properties. These surfaces
        // use flat colors, so the texture loader can skip their old slots.
        static const struct { const char* texture; float rgb[3]; } flatMaterials[] = {
            {"texture0.png", {.63f, .60f, .55f}}, // concrete and lamp fixtures
            {"texture2.jpg", {.31f, .33f, .35f}}, // curtain rods
            {"texture4.png", {.52f, .34f, .20f}}, // wood
        };
        for(auto& m:materials){
            if(!m.texture)continue;
            for(const auto& flat:flatMaterials)if(textureFiles[m.texture-1]==flat.texture){
                memcpy(m.color,flat.rgb,sizeof(m.color));
                m.texture=0;
                break;
            }
        }
        loaded=true;if(logFile){fprintf(logFile,"Legacy arena: %u original objects, %u materials, %u texture slots.\n",no,nm,nt);fflush(logFile);}
    }
    void loadTextures();
    bool raycast(unsigned index,const PhMat34& pose,PhVec3 origin,PhVec3 direction,float& nearest,const std::vector<PhVec3>* cloth=nullptr)const{
        origin=pose%origin;PhVec3 d;pose.M.multiplyByTranspose(direction,d);bool found=false;const auto& o=objects[index];const auto& vertices=cloth?*cloth:o.vertices;
        for(const auto& t:o.triangles){PhVec3 a=vertices[t.index[0]],e1=vertices[t.index[1]]-a,e2=vertices[t.index[2]]-a,h=d.cross(e2);
            float det=e1.dot(h);if(fabsf(det)<1e-8f)continue;float inv=1/det;PhVec3 s=origin-a;float u=inv*s.dot(h);if(u<0 || u>1)continue;
            PhVec3 q=s.cross(e1);float v=inv*d.dot(q);if(v<0 || v+u>1)continue;float distance=inv*e2.dot(q);
            if(distance>.02f && distance<nearest){nearest=distance;found=true;}}
        return found;
    }
    void drawObject(unsigned index,const PhMat34& pose,bool depth=false,const std::vector<PhVec3>* cloth=nullptr,const std::vector<PhVec3>* clothNormals=nullptr){
        auto& o=objects[index];glPushMatrix();float matrix[16];pose.getColumnMajor44(matrix);glMultMatrixf(matrix);
        GLuint& list=depth?o.shadow:o.display;bool compile=!cloth && !list;
        if(!cloth && list)glCallList(list);
        else{
            if(compile){list=glGenLists(1);glNewList(list,GL_COMPILE_AND_EXECUTE);}
            unsigned last=~0u;
            for(const auto& t:o.triangles){
                if(!depth && last!=t.material){auto& m=materials[t.material];last=t.material;
                    glColor3fv(m.color);float e[]={m.color[0]*std::min(.45f,m.emission*.3f),m.color[1]*std::min(.45f,m.emission*.3f),m.color[2]*std::min(.45f,m.emission*.3f),1};
                    glMaterialfv(GL_FRONT_AND_BACK,GL_EMISSION,e);float s[]={m.specular*.35f,m.specular*.35f,m.specular*.35f,1};glMaterialfv(GL_FRONT_AND_BACK,GL_SPECULAR,s);
                    if(m.texture){glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,textures[m.texture-1]);}else glDisable(GL_TEXTURE_2D);
                }
                PhVec3 normal;if(cloth){normal=((*cloth)[t.index[1]]-(*cloth)[t.index[0]]).cross((*cloth)[t.index[2]]-(*cloth)[t.index[0]]);normal.normalize();}
                glBegin(GL_TRIANGLES);for(int c=0;c<3;++c){if(!depth){const auto& m=materials[t.material];
                    glTexCoord3f(t.uv[c*2]*m.scale[0],t.uv[c*2+1]*m.scale[1],m.texture?1.f:0.f);glNormal3fv(clothNormals?&(*clothNormals)[t.index[c]].x:cloth?&normal.x:t.normals+c*3);}
                    glVertex3fv(cloth?&(*cloth)[t.index[c]].x:&o.vertices[t.index[c]].x);}glEnd();
            }
            if(compile)glEndList();
        }
        glPopMatrix();glDisable(GL_TEXTURE_2D);const float off[]={0,0,0,1};glMaterialfv(GL_FRONT_AND_BACK,GL_EMISSION,off);
    }
    void releaseMeshes(PhPhysicsSDK* sdk){for(auto& o:objects){if(o.convex)sdk->releaseConvexMesh(*o.convex);if(o.collision)sdk->releaseTriangleMesh(*o.collision);if(o.clothMesh)sdk->releaseClothMesh(*o.clothMesh);}}
};
