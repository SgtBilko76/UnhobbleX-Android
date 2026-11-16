// Included inside Physics. Every SDK write belongs to the simulation owner.
void ensureLegacy(){
    if(legacy.loaded)return;legacy.load();
    // The edited Blender level moves both curtains and adds a third panel/rod.
    for(auto& o:legacy.objects)if(o.name=="Verho oikea" || o.name=="verho vasen" || o.name=="Cube.001" || o.name=="Cube.002")o.pose.t.z+=9.f;
    for(const char* name:{"Verho oikea","Cube.001"}){auto it=std::find_if(legacy.objects.begin(),legacy.objects.end(),[&](const LegacyScene::Object& o){return o.name==name;});
        if(it!=legacy.objects.end()){auto extra=*it;extra.name+=std::string(".001 edited");extra.pose.t.z+=3.1f;legacy.objects.push_back(std::move(extra));}}
    for(auto& o:legacy.objects){
        if(o.kind==0 || o.kind==2 || o.kind==5)continue;
        std::vector<PhU32> indices;for(const auto& t:o.triangles)indices.insert(indices.end(),t.index,t.index+3);
        if(o.kind==3){PhConvexMeshDesc d;d.numVertices=PhU32(o.vertices.size());d.points=o.vertices.data();d.pointStrideBytes=sizeof(PhVec3);d.flags=PH_CF_COMPUTE_CONVEX;
            o.convex=sdk->createConvexMesh(d);require(o.convex!=nullptr,"Cannot create goblet collision.");
        }else if(o.kind==4){PhClothMeshDesc d;d.numVertices=PhU32(o.vertices.size());d.numTriangles=PhU32(indices.size()/3);d.points=o.vertices.data();d.triangles=indices.data();d.pointStrideBytes=sizeof(PhVec3);d.triangleStrideBytes=12;
            o.clothMesh=sdk->createClothMesh(d);require(o.clothMesh!=nullptr,"Cannot create curtain mesh.");
        }else{PhTriangleMeshDesc d;d.numVertices=PhU32(o.vertices.size());d.numTriangles=PhU32(indices.size()/3);d.points=o.vertices.data();d.triangles=indices.data();d.pointStrideBytes=sizeof(PhVec3);d.triangleStrideBytes=12;
            o.collision=sdk->createTriangleMesh(d);require(o.collision!=nullptr,"Cannot create room collision.");}
    }
}
void buildLegacy(){
    for(unsigned i=0;i<legacy.objects.size();++i){auto& o=legacy.objects[i];if(!o.kind || o.kind==5)continue;
        if(o.kind==4){
            auto result=std::make_unique<Curtain>();result->object=i;result->count=PhU32(o.vertices.size());result->indexCount=PhU32(o.triangles.size()*3);
            result->positions.resize(result->count);result->normals.resize(result->count);result->indices.resize(result->indexCount);
            for(unsigned v=0;v<result->count;++v)result->positions[v]=o.pose*o.vertices[v];
            result->normals.assign(result->count,PhVec3(0,0,0));
            for(const auto& t:o.triangles){PhVec3 n=(result->positions[t.index[1]]-result->positions[t.index[0]]).cross(result->positions[t.index[2]]-result->positions[t.index[0]]);
                for(unsigned k=0;k<3;++k)result->normals[t.index[k]]+=n;}
            for(auto& n:result->normals){if(n.magnitudeSquared()>1e-10f)n.normalize();else n=PhVec3(0,0,1);}
            struct {PhClothDesc d;unsigned padding[32]={};} descriptor;auto& d=descriptor.d;
            d.clothMesh=o.clothMesh;d.globalPose=o.pose;d.flags=PH_CLF_GRAVITY|PH_CLF_BENDING|PH_CLF_DAMPING|PH_CLF_COLLISION_TWOWAY|PH_CLF_FLUID_COLLISION;
            d.toFluidResponseCoefficient=.5f;d.fromFluidResponseCoefficient=.25f;
            d.thickness=.035f;d.density=.175f;d.bendingStiffness=.35f;d.stretchingStiffness=.95f;d.dampingCoefficient=.18f;d.friction=.4f;d.solverIterations=8;
            d.meshData.verticesPosBegin=result->positions.data();d.meshData.verticesNormalBegin=result->normals.data();d.meshData.verticesPosByteStride=d.meshData.verticesNormalByteStride=sizeof(PhVec3);
            d.meshData.maxVertices=result->count;d.meshData.numVerticesPtr=&result->count;d.meshData.indicesBegin=result->indices.data();d.meshData.indicesByteStride=4;
            d.meshData.maxIndices=result->indexCount;d.meshData.numIndicesPtr=&result->indexCount;d.meshData.dirtyBufferFlagsPtr=&result->dirty;
            result->cloth=scene->createCloth(d);
            require(result->cloth!=nullptr,"Cannot create curtains.");
            require(!(result->cloth->getFlags()&PH_CLF_HARDWARE),"Curtain selected hardware physics.");
            for(auto v:o.pins)result->cloth->attachVertexToGlobalPosition(v,o.pose*o.vertices[v]);
            curtains.push_back(std::move(result));continue;
        }
        PhBoxShapeDesc cube;PhConvexShapeDesc convex;PhTriangleMeshShapeDesc triangle;PhShapeDesc* shape=nullptr;
        if(o.kind==2){cube.dimensions=o.half;shape=&cube;}else if(o.kind==3){convex.meshData=o.convex;shape=&convex;}else{triangle.meshData=o.collision;shape=&triangle;}
        PhMaterialDesc md;md.staticFriction=std::clamp(o.friction,.1f,1.f);md.dynamicFriction=md.staticFriction*.8f;md.restitution=std::clamp(o.restitution,0.f,.4f);
        PhMaterial* material=scene->createMaterial(md);require(material!=nullptr,"Cannot create original prop material.");shape->materialIndex=material->getMaterialIndex();
        PhActorDesc d;d.globalPose=o.pose;d.shapes.pushBack(shape);PhBodyDesc body;
        bool dynamic=o.kind==2 || o.kind==3;
        if(dynamic){d.body=&body;body.mass=std::max(.01f,o.mass);body.angularDamping=.08f;body.linearDamping=.03f;
            if(o.group==3)body.flags|=PH_BF_KINEMATIC;}
        Box b{actor(d),o.half,dynamic,false,o.pose};b.legacyObject=int(i);b.home=o.pose.t;boxes.push_back(b);
    }
    if(logFile){fprintf(logFile,"Original arena created: %u CPU rigid props, %u CPU curtains.\n",unsigned(std::count_if(boxes.begin(),boxes.end(),[](const Box& b){return b.dynamic;})),unsigned(curtains.size()));fflush(logFile);}
}
void wakeGoblet(PhVec3 point,float radius){
    if(combat.destroyed>=37 || (point-PhVec3(-8.94f,1.4f,23.2f)).magnitudeSquared()>(radius+2)*(radius+2))return;
    for(auto& b:boxes)if(b.legacyObject>=0 && legacy.objects[size_t(b.legacyObject)].group==3 && (b.actor->getGlobalPosition()-point).magnitudeSquared()<radius*radius){
        if(b.actor->readBodyFlag(PH_BF_KINEMATIC)){b.actor->clearBodyFlag(PH_BF_KINEMATIC);b.actor->wakeUp();++combat.destroyed;combat.score+=10;}
    }
}
void stepCurtains(const watergun::Shot&){
    for(auto& c:curtains){
        if(!c->cloth->isSleeping())c->cloth->setWindAcceleration({1.6f+sinf(float(simulatedSeconds)*1.1f)*.8f,.15f,cosf(float(simulatedSeconds)*.7f)*.5f});
        for(const auto& e:effects)if(e.kind==shooter::EffectKind::Implosion || (e.kind==shooter::EffectKind::Explosion && e.age<dt*1.5f)){
            for(unsigned v=0;v<c->count;v+=2){PhVec3 force=shooter::pull(c->positions[v],e.position,shooter::effectRadius(e),e.kind==shooter::EffectKind::Implosion?dt*12*shooter::vacuumStrength(e):2.f);
                if(e.kind!=shooter::EffectKind::Implosion)force=-force;if(force.magnitudeSquared()>0)c->cloth->addForceAtVertex(force,v,PH_VELOCITY_CHANGE);}
        }
    }
    if(stepNumber%4==0){
        for(PhU32 i=0;i<count;i+=3)if(particles[i].velocity.magnitudeSquared()>4)wakeGoblet(particles[i].position,.45f);
        for(const auto& b:boxes)if(b.dynamic && b.kind==shooter::BodyKind::Ball && b.actor->getLinearVelocity().magnitudeSquared()>1)wakeGoblet(b.actor->getGlobalPosition(),.7f);
    }
}
