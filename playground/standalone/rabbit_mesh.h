// Loads a user's local ASCII PLY rabbit. The mesh is runtime data, not bundled
// source. Rendering and CPU PhysX cooking consume the same scaled triangles.
struct RabbitMesh {
    std::vector<PhVec3> vertices,normals;
    std::vector<PhU32> indices;
    float height=5.4f;
    void load(const char* path){
        std::ifstream input(path);require(input.good(),"Rabbit mesh missing. Run the launcher with -BunnyMesh pointing to your local bunny.ply.");
        std::string line;require(bool(std::getline(input,line)) && line.find("ply")==0,"Rabbit mesh is not a PLY file.");
        unsigned vertexCount=0,faceCount=0;bool ascii=false,header=false,inVertices=false;
        std::vector<std::string> properties;
        while(std::getline(input,line)){
            std::istringstream row(line);std::string tag;row>>tag;
            if(tag=="format"){std::string format;row>>format;ascii=format=="ascii";}
            else if(tag=="element"){std::string type;unsigned count=0;row>>type>>count;inVertices=type=="vertex";if(inVertices)vertexCount=count;else if(type=="face")faceCount=count;}
            else if(tag=="property" && inVertices){std::string type,name;row>>type>>name;require(type!="list","PLY vertex lists are unsupported.");properties.push_back(name);}
            else if(tag=="end_header"){header=true;break;}
        }
        require(ascii && header && vertexCount>=3 && vertexCount<=250000 && faceCount>0 && faceCount<=500000 && properties.size()<=32,"Unsupported rabbit PLY header.");
        auto property=[&](const char* name){auto found=std::find(properties.begin(),properties.end(),name);require(found!=properties.end(),"PLY lacks a coordinate property.");return size_t(found-properties.begin());};
        size_t px=property("x"),py=property("y"),pz=property("z");vertices.resize(vertexCount);
        PhVec3 lower(1e30f,1e30f,1e30f),upper(-1e30f,-1e30f,-1e30f);
        for(unsigned i=0;i<vertexCount;++i){require(bool(std::getline(input,line)),"Truncated rabbit vertices.");std::istringstream row(line);std::vector<float> values(properties.size());
            for(float& v:values)require(bool(row>>v) && std::isfinite(v),"Invalid rabbit vertex.");
            PhVec3 p(values[px],values[py],values[pz]);vertices[i]=p;
            lower.x=std::min(lower.x,p.x);lower.y=std::min(lower.y,p.y);lower.z=std::min(lower.z,p.z);
            upper.x=std::max(upper.x,p.x);upper.y=std::max(upper.y,p.y);upper.z=std::max(upper.z,p.z);
        }
        require(upper.y-lower.y>1e-6f,"Rabbit mesh has no height.");float scale=height/(upper.y-lower.y);
        PhVec3 center((lower.x+upper.x)*0.5f,lower.y,(lower.z+upper.z)*0.5f);
        for(auto& p:vertices){p=(p-center)*scale;p.y+=0.025f;}
        indices.clear();indices.reserve(size_t(faceCount)*3);
        for(unsigned i=0;i<faceCount;++i){require(bool(std::getline(input,line)),"Truncated rabbit faces.");std::istringstream row(line);unsigned count=0;require(bool(row>>count) && count>=3 && count<=32,"Invalid rabbit face.");
            std::vector<PhU32> face(count);for(auto& index:face)require(bool(row>>index) && index<vertexCount,"Rabbit index is out of range.");
            for(unsigned j=1;j+1<count;++j){PhVec3 normal=(vertices[face[j]]-vertices[face[0]]).cross(vertices[face[j+1]]-vertices[face[0]]);
                if(normal.magnitudeSquared()>1e-12f){indices.push_back(face[0]);indices.push_back(face[j]);indices.push_back(face[j+1]);}}
        }
        require(!indices.empty(),"Rabbit contains no valid triangles.");
        double volume=0;for(size_t i=0;i<indices.size();i+=3)volume+=vertices[indices[i]].dot(vertices[indices[i+1]].cross(vertices[indices[i+2]]));
        if(volume<0)for(size_t i=0;i<indices.size();i+=3)std::swap(indices[i+1],indices[i+2]);
        normals.assign(vertexCount,PhVec3(0,0,0));
        for(size_t i=0;i<indices.size();i+=3){PhU32 a=indices[i],b=indices[i+1],c=indices[i+2];PhVec3 n=(vertices[b]-vertices[a]).cross(vertices[c]-vertices[a]);normals[a]+=n;normals[b]+=n;normals[c]+=n;}
        for(auto& normal:normals){if(normal.magnitudeSquared()>1e-12f)normal.normalize();else normal=PhVec3(0,1,0);}
        if(logFile){fprintf(logFile,"Rabbit mesh: %u vertices, %u triangles, height %.2f.\n",vertexCount,unsigned(indices.size()/3),height);fflush(logFile);}
    }
};

