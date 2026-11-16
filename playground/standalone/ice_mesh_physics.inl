// Build a bounded convex surface enclosing a selected water patch. PhysX's
// collider uses a convex approximation; the visible surface follows the droplets.
std::shared_ptr<IceMesh> cookIceMesh(const std::vector<PhVec3>& points,PhVec3 center){
    std::vector<PhVec3> hull;hull.reserve(26);
    for(int x=-1;x<=1;++x)for(int y=-1;y<=1;++y)for(int z=-1;z<=1;++z){
        if(!x && !y && !z)continue;PhVec3 direction{float(x),float(y),float(z)};direction.normalize();
        float best=-1e30f;PhVec3 extreme;for(const auto& p:points){float d=(p-center).dot(direction);if(d>best){best=d;extreme=p-center;}}
        hull.push_back(extreme+direction*.26f);
    }
    PhConvexMeshDesc desc;desc.numVertices=PhU32(hull.size());desc.points=hull.data();desc.pointStrideBytes=sizeof(PhVec3);desc.flags=PH_CF_COMPUTE_CONVEX;
    PhConvexMesh* collision=sdk->createConvexMesh(desc);if(!collision)return {};
    PhConvexMeshDesc data;if(!collision->saveToDesc(data) || !data.points || !data.triangles || !data.numTriangles || data.numTriangles>64){sdk->releaseConvexMesh(*collision);return {};}
    auto result=std::make_shared<IceMesh>();result->collision=collision;result->hull.reserve(data.numTriangles*3);
    for(PhU32 i=0;i<data.numTriangles;++i){const unsigned char* face=(const unsigned char*)data.triangles+size_t(i)*data.triangleStrideBytes;
        for(unsigned j=0;j<3;++j){PhU32 index=0;if(data.flags&PH_CF_16_BIT_INDICES){PhU16 v;memcpy(&v,face+j*2,2);index=v;}else memcpy(&index,face+j*4,4);
            if(index>=data.numVertices){sdk->releaseConvexMesh(*collision);return {};}
            PhVec3 p;memcpy(&p,(const unsigned char*)data.points+size_t(index)*data.pointStrideBytes,sizeof p);result->hull.push_back(p);}}
    result->triangles=iceSurface(points,center);if(!iceSurfaceConnected(result->triangles)){sdk->releaseConvexMesh(*collision);return {};}
    return result;
}
