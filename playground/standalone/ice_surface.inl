// March a compact distance field through a consistent tetrahedral grid. This
// produces closed, faceted surfaces around the particle positions, including
// concavities; the SDK uses the separately cooked convex approximation.
std::vector<PhVec3> iceSurface(const std::vector<PhVec3>& points,PhVec3 center){
    constexpr float cell=.24f,radius=.26f;PhVec3 lo(1e9f,1e9f,1e9f),hi(-1e9f,-1e9f,-1e9f);
    for(auto p:points){p-=center;lo.min(p);hi.max(p);}lo-=PhVec3(radius+cell,radius+cell,radius+cell);hi+=PhVec3(radius+cell,radius+cell,radius+cell);
    int nx=int(ceilf((hi.x-lo.x)/cell))+1,ny=int(ceilf((hi.y-lo.y)/cell))+1,nz=int(ceilf((hi.z-lo.z)/cell))+1;
    if(nx>48 || ny>48 || nz>48)return {};
    std::vector<float> field(size_t(nx)*ny*nz);auto idx=[&](int x,int y,int z){return (size_t(z)*ny+y)*nx+x;};
    std::vector<std::vector<PhVec3>> bins(field.size());
    for(auto point:points){PhVec3 p=point-center;int x=std::clamp(int((p.x-lo.x)/cell),0,nx-1),y=std::clamp(int((p.y-lo.y)/cell),0,ny-1),z=std::clamp(int((p.z-lo.z)/cell),0,nz-1);bins[idx(x,y,z)].push_back(p);}
    // Only points in nearby grid cells can influence this sample.
    for(int z=0;z<nz;++z)for(int y=0;y<ny;++y)for(int x=0;x<nx;++x){PhVec3 q=lo+PhVec3(x*cell,y*cell,z*cell);float nearest=radius*radius+1.f;
        for(int dz=-2;dz<=1;++dz)for(int dy=-2;dy<=1;++dy)for(int dx=-2;dx<=1;++dx){int a=x+dx,b=y+dy,c=z+dz;if(a<0 || a>=nx || b<0 || b>=ny || c<0 || c>=nz)continue;
            for(const auto& p:bins[idx(a,b,c)])nearest=std::min(nearest,(p-q).magnitudeSquared());}
        field[idx(x,y,z)]=radius*radius-nearest+1e-6f;}
    static const int corner[8][3]={{0,0,0},{1,0,0},{1,1,0},{0,1,0},{0,0,1},{1,0,1},{1,1,1},{0,1,1}};
    static const int tets[6][4]={{0,5,1,6},{0,1,2,6},{0,2,3,6},{0,3,7,6},{0,7,4,6},{0,4,5,6}};
    std::vector<PhVec3> out;
    for(int z=0;z<nz-1;++z)for(int y=0;y<ny-1;++y)for(int x=0;x<nx-1;++x){PhVec3 v[8];float value[8];
        for(int c=0;c<8;++c){int a=x+corner[c][0],b=y+corner[c][1],d=z+corner[c][2];v[c]=lo+PhVec3(a*cell,b*cell,d*cell);value[c]=field[idx(a,b,d)];}
        for(const auto& tetra:tets){int in[4],outside[4],ni=0,no=0;PhVec3 inward(0,0,0),outward(0,0,0);
            for(int j:tetra){if(value[j]>=0){in[ni++]=j;inward+=v[j];}else{outside[no++]=j;outward+=v[j];}}
            if(!ni || !no)continue;inward/=float(ni);outward/=float(no);
            auto edge=[&](int a,int b){if(a>b)std::swap(a,b);float t=value[a]/(value[a]-value[b]);return v[a]+(v[b]-v[a])*t;};
            auto emit=[&](PhVec3 a,PhVec3 b,PhVec3 c){PhVec3 n=(b-a).cross(c-a);if(n.magnitudeSquared()<1e-20f)return;if(n.dot(outward-inward)<0)std::swap(b,c);out.push_back(a);out.push_back(b);out.push_back(c);};
            if(ni==1){emit(edge(in[0],outside[0]),edge(in[0],outside[1]),edge(in[0],outside[2]));}
            else if(ni==3){emit(edge(outside[0],in[0]),edge(outside[0],in[1]),edge(outside[0],in[2]));}
            else{PhVec3 a=edge(in[0],outside[0]),b=edge(in[0],outside[1]),c=edge(in[1],outside[0]),d=edge(in[1],outside[1]);emit(a,b,c);emit(b,d,c);}
        }}
    return out;
}
// Reject disconnected triangle islands. Using one collider for multiple visual
// islands makes them appear to float rigidly around a shared invisible origin.
bool iceSurfaceConnected(const std::vector<PhVec3>& triangles){
    if(triangles.empty() || triangles.size()%3)return false;
    using Key=std::array<int,3>;std::map<Key,unsigned> ids;std::vector<unsigned> parent;
    auto vertex=[&](PhVec3 p){Key k{int(lroundf(p.x*10000)),int(lroundf(p.y*10000)),int(lroundf(p.z*10000))};auto it=ids.find(k);if(it!=ids.end())return it->second;unsigned id=unsigned(parent.size());ids[k]=id;parent.push_back(id);return id;};
    auto root=[&](unsigned id){while(parent[id]!=id){parent[id]=parent[parent[id]];id=parent[id];}return id;};
    for(size_t i=0;i<triangles.size();i+=3){unsigned a=vertex(triangles[i]),b=vertex(triangles[i+1]),c=vertex(triangles[i+2]);parent[root(b)]=root(a);parent[root(c)]=root(a);}
    unsigned components=0;for(unsigned i=0;i<parent.size();++i)if(root(i)==i && ++components>1)return false;return components==1;
}
// Exposed droplets have fewer close neighbours. Retain that deterministic order
// so thawing begins at the surface, not at an arbitrary particle birth order.
void orderIceSurface(std::vector<PhVec3>& points){
    using Key=std::array<int,3>;constexpr float grid=.32f;
    auto key=[=](PhVec3 p){return Key{int(floorf(p.x/grid)),int(floorf(p.y/grid)),int(floorf(p.z/grid))};};
    std::map<Key,std::vector<unsigned>> bins;for(unsigned i=0;i<points.size();++i)bins[key(points[i])].push_back(i);
    struct Entry{PhVec3 point;unsigned neighbours;float radius2;};std::vector<Entry> order;order.reserve(points.size());
    for(const auto& p:points){Key k=key(p);unsigned neighbours=0;for(int z=-1;z<=1;++z)for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){auto it=bins.find(Key{k[0]+x,k[1]+y,k[2]+z});if(it==bins.end())continue;
        for(unsigned i:it->second)if((points[i]-p).magnitudeSquared()<grid*grid)++neighbours;}
        order.push_back({p,neighbours,p.magnitudeSquared()});}
    std::stable_sort(order.begin(),order.end(),[](const Entry& a,const Entry& b){return a.neighbours!=b.neighbours?a.neighbours<b.neighbours:a.radius2>b.radius2;});
    for(size_t i=0;i<points.size();++i)points[i]=order[i].point;
}
// Select the closest physically connected patch, including a single droplet.
// Disconnected droplets never become islands sharing one rigid actor.
std::vector<unsigned> connectedIcePatch(const std::vector<PhVec3>& points,PhVec3 origin,PhVec3 direction){
    using Key=std::array<int,3>;constexpr float cell=.34f,reach2=cell*cell;
    auto key=[=](PhVec3 p){return Key{int(floorf(p.x/cell)),int(floorf(p.y/cell)),int(floorf(p.z/cell))};};
    std::map<Key,std::vector<unsigned>> bins;std::vector<unsigned> parent(points.size());
    for(unsigned i=0;i<points.size();++i){parent[i]=i;bins[key(points[i])].push_back(i);}
    auto root=[&](unsigned i){while(parent[i]!=i){parent[i]=parent[parent[i]];i=parent[i];}return i;};
    for(unsigned i=0;i<points.size();++i){Key k=key(points[i]);for(int z=-1;z<=1;++z)for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){auto it=bins.find(Key{k[0]+x,k[1]+y,k[2]+z});if(it==bins.end())continue;
        for(unsigned j:it->second)if(j<i && (points[i]-points[j]).magnitudeSquared()<=reach2){unsigned a=root(i),b=root(j);if(a!=b)parent[a]=b;}}}
    struct Group{std::vector<unsigned> indices;float score=1e30f;};std::map<unsigned,Group> groups;
    for(unsigned i=0;i<points.size();++i){auto& g=groups[root(i)];g.indices.push_back(i);PhVec3 delta=points[i]-origin;float along=delta.dot(direction);
        g.score=std::min(g.score,along+2.f*(delta-direction*along).magnitude());}
    const Group* best=nullptr;for(const auto& item:groups)if(!best || item.second.score<best->score)best=&item.second;
    return best?best->indices:std::vector<unsigned>{};
}
