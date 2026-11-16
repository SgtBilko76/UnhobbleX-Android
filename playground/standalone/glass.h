// Impact-centred radial fracture polygons are shared by rendering and PhysX.
namespace glass {
constexpr unsigned perPane=150,total=perPane*4;
struct Point {float x,y;};
struct Piece {unsigned panel=0;PhVec3 offset,half;float area=0;std::vector<PhVec3> outline;PhConvexMesh* mesh=nullptr;GLuint display=0,shadow=0;};
struct Cache {std::vector<Piece> pieces;bool ready=false;
    std::vector<std::shared_ptr<Piece>> fractures;
    void releaseFractures(PhPhysicsSDK* sdk){for(auto& p:fractures)if(p->mesh){sdk->releaseConvexMesh(*p->mesh);p->mesh=nullptr;}fractures.clear();}
    void release(PhPhysicsSDK* sdk){releaseFractures(sdk);for(auto& p:pieces)if(p.mesh)sdk->releaseConvexMesh(*p.mesh);}
};
constexpr unsigned houseFirst=4,roofFirst=10,floorFirst=14,tankFirst=18,paneCount=22,templateCount=6,cookedTotal=templateCount*perPane;
// The glass house stands on its own island north of the start area, reached by an L-shaped bridge.
inline PhVec3 houseCenter(){return {9.4f,.4f,113.87358f};}
inline float templateWidth(unsigned t){return t==5?3.8f:t<2 || t==4?9.6f:12.6f;}
inline float templateHeight(unsigned t){return t==5?2.5f:t==4?6.3f:6.f;}
struct Panel {PhMat34 pose;unsigned type;};
inline const std::vector<Panel>& panels(){static const auto data=[](){std::vector<Panel> v;
    auto upright=[&](PhVec3 p,unsigned type,bool sideways){Panel d;d.pose.id();d.pose.t=p;if(sideways)d.pose.M.rotY(1.5707963268f);d.type=type;v.push_back(d);};
    PhVec3 p=demos::center(demos::Tank);
    upright(p+PhVec3(-6.15f,3,0),0,true);upright(p+PhVec3(6.15f,3,0),1,true);
    upright(p+PhVec3(0,3,-4.95f),2,false);upright(p+PhVec3(0,3,4.95f),3,false);
    p=houseCenter();for(float x:{6.3f,-6.3f})for(float z:{-4.8f,4.8f})upright(p+PhVec3(x,3,z),0,true);
    for(float z:{-9.6f,9.6f})upright(p+PhVec3(0,3,z),2,false);
    for(float y:{6.f,0.f})for(float x:{-3.15f,3.15f})for(float z:{-4.8f,4.8f}){Panel d;d.pose.id();d.pose.t=p+PhVec3(x,y,z);
        d.pose.M.setColumn(0,PhVec3(0,0,1));d.pose.M.setColumn(1,PhVec3(1,0,0));d.pose.M.setColumn(2,PhVec3(0,1,0));d.type=4;v.push_back(d);}
    p+=PhVec3(0,1.6f,0); // tank floor .75, top 3.25 in world coordinates
    upright(p+PhVec3(-1.9f,0,0),5,true);upright(p+PhVec3(1.9f,0,0),5,true);
    upright(p+PhVec3(0,0,-1.9f),5,false);upright(p+PhVec3(0,0,1.9f),5,false);
    return v;}();return data;}
inline PhMat34 pose(unsigned panel){return panels().at(panel).pose;}
inline unsigned type(unsigned panel){return panels().at(panel).type;}
inline float width(unsigned panel){return templateWidth(type(panel));}
inline float height(unsigned panel){return templateHeight(type(panel));}
// Concentric, uneven rings and radial cracks, clipped to the actual pane.
// Adjacent pieces share their edges, and the crack origin is the impact point.
inline std::vector<Piece> fracture(unsigned panel, PhVec3 impact, uint32_t rng){
    const float w=width(panel),h=height(panel),pi=3.14159265358979323846f;
    Point origin{std::clamp(impact.x,-w*.5f+.005f,w*.5f-.005f),std::clamp(impact.y,-h*.5f+.005f,h*.5f-.005f)};
    constexpr int rays=24,rings=9;std::array<float,rays+1> angle{};
    float rotation=shooter::random(rng)*2*pi;
    for(int i=0;i<rays;++i)angle[i]=rotation+(float(i)+(shooter::random(rng)-.5f)*.35f)*2*pi/rays;
    angle[rays]=angle[0]+2*pi;
    float reach=sqrtf(w*w+h*h)*1.1f;std::array<float,rings+1> radius{};
    for(int i=1;i<=rings;++i)radius[i]=reach*powf(float(i)/rings,2.2f);
    auto clip=[](std::vector<Point> poly,int axis,float limit,bool lower){std::vector<Point> out;if(poly.empty())return out;
        auto coord=[axis](Point p){return axis?p.y:p.x;};Point a=poly.back();float da=(coord(a)-limit)*(lower?1.f:-1.f);
        for(Point b:poly){float db=(coord(b)-limit)*(lower?1.f:-1.f);if((da>=0)!=(db>=0)){float t=da/(da-db);out.push_back({a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t});}if(db>=0)out.push_back(b);a=b;da=db;}return out;};
    std::vector<Piece> result;
    for(int r=0;r<rays;++r)for(int k=0;k<rings;++k){auto point=[&](float a,float d){return Point{origin.x+cosf(a)*d,origin.y+sinf(a)*d};};
        std::vector<Point> poly;if(k==0)poly={origin,point(angle[r],radius[1]),point(angle[r+1],radius[1])};
        else poly={point(angle[r],radius[k]),point(angle[r],radius[k+1]),point(angle[r+1],radius[k+1]),point(angle[r+1],radius[k])};
        poly=clip(std::move(poly),0,-w*.5f,true);poly=clip(std::move(poly),0,w*.5f,false);poly=clip(std::move(poly),1,-h*.5f,true);poly=clip(std::move(poly),1,h*.5f,false);
        if(poly.size()<3)continue;float twice=0;Point center{0,0};for(size_t j=0;j<poly.size();++j){Point a=poly[j],b=poly[(j+1)%poly.size()];float c=a.x*b.y-b.x*a.y;twice+=c;center.x+=(a.x+b.x)*c;center.y+=(a.y+b.y)*c;}
        if(twice<.002f)continue;center.x/=3*twice;center.y/=3*twice;Piece p;p.panel=type(panel);p.area=twice*.5f;p.offset=PhVec3(center.x,center.y,0);p.half=PhVec3(0,0,.04f);
        for(Point v:poly){PhVec3 q(v.x-center.x,v.y-center.y,0);p.outline.push_back(q);p.half.x=std::max(p.half.x,fabsf(q.x));p.half.y=std::max(p.half.y,fabsf(q.y));}result.push_back(std::move(p));}
    return result;
}
// Each shard collides as the smallest rectangle around its outline (turned to fit), so impacts
// need no convex cooking and the SDK handles cheap box contacts. Returns half extents and local pose.
inline void shardBox(const Piece& p,PhVec3& half,PhMat34& local){
    float best=1e30f,angle=0,lo[2]={0,0},hi[2]={0,0};
    for(size_t i=0;i<p.outline.size();++i){PhVec3 e=p.outline[(i+1)%p.outline.size()]-p.outline[i];float len=sqrtf(e.x*e.x+e.y*e.y);if(len<1e-5f)continue;
        float c=e.x/len,s=e.y/len,mnx=1e9f,mxx=-1e9f,mny=1e9f,mxy=-1e9f;
        for(const auto& v:p.outline){float x=v.x*c+v.y*s,y=-v.x*s+v.y*c;mnx=std::min(mnx,x);mxx=std::max(mxx,x);mny=std::min(mny,y);mxy=std::max(mxy,y);}
        float area=(mxx-mnx)*(mxy-mny);if(area<best){best=area;angle=atan2f(s,c);lo[0]=mnx;lo[1]=mny;hi[0]=mxx;hi[1]=mxy;}}
    local.id();if(best>=1e30f){half=PhVec3(std::max(p.half.x,.01f),std::max(p.half.y,.01f),.04f);return;}
    half=PhVec3(std::max((hi[0]-lo[0])*.5f,.01f),std::max((hi[1]-lo[1])*.5f,.01f),.04f);
    float cx=(lo[0]+hi[0])*.5f,cy=(lo[1]+hi[1])*.5f,c=cosf(angle),s=sinf(angle);local.M.rotZ(angle);local.t=PhVec3(cx*c-cy*s,cx*s+cy*c,0);
}
inline void make(Cache& out){
    for(unsigned panel=0;panel<templateCount;++panel){float w=templateWidth(panel),h=templateHeight(panel);uint32_t rng=0x92e7a13u+panel*8731;std::vector<Point> seeds;
        // Irregular fracture: some cells are packed around a handful of centres (small
        // splinters), others sit in open glass (large panes). A minimum spacing keeps every
        // cell a valid polygon.
        std::vector<Point> centres;for(unsigned c=0;c<12;++c)centres.push_back({-w*.5f+shooter::random(rng)*w,-h*.5f+shooter::random(rng)*h});
        const float spacing=.13f;
        while(seeds.size()<perPane){Point p{0,0};bool placed=false;
            for(unsigned attempt=0;attempt<400 && !placed;++attempt){
                if(shooter::random(rng)<.6f){Point c=centres[size_t(shooter::random(rng)*float(centres.size()))%centres.size()];float spread=.25f+shooter::random(rng)*shooter::random(rng)*1.6f;
                    p={c.x+(shooter::random(rng)+shooter::random(rng)-1)*spread,c.y+(shooter::random(rng)+shooter::random(rng)-1)*spread};}
                else p={-w*.5f+shooter::random(rng)*w,-h*.5f+shooter::random(rng)*h};
                if(fabsf(p.x)>w*.5f-.04f || fabsf(p.y)>h*.5f-.04f)continue;
                bool clear=true;for(const Point& q:seeds)if((q.x-p.x)*(q.x-p.x)+(q.y-p.y)*(q.y-p.y)<spacing*spacing){clear=false;break;}
                placed=clear;}
            if(!placed)p={-w*.5f+.1f+shooter::random(rng)*(w-.2f),-h*.5f+.1f+shooter::random(rng)*(h-.2f)};
            seeds.push_back(p);}
        for(size_t i=0;i<seeds.size();++i){std::vector<Point> poly={{-w*.5f,-h*.5f},{w*.5f,-h*.5f},{w*.5f,h*.5f},{-w*.5f,h*.5f}};
            for(size_t j=0;j<seeds.size() && !poly.empty();++j)if(i!=j){Point n{seeds[j].x-seeds[i].x,seeds[j].y-seeds[i].y};float d=(seeds[j].x*seeds[j].x+seeds[j].y*seeds[j].y-seeds[i].x*seeds[i].x-seeds[i].y*seeds[i].y)*.5f;std::vector<Point> clipped;
                Point a=poly.back();float da=a.x*n.x+a.y*n.y-d;
                for(Point b:poly){float db=b.x*n.x+b.y*n.y-d;if((da<=0)!=(db<=0)){float t=da/(da-db);clipped.push_back({a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t});}if(db<=0)clipped.push_back(b);a=b;da=db;}poly=std::move(clipped);}
            require(poly.size()>=3,"Degenerate glass fracture cell.");float area=0;Point center{0,0};
            for(size_t k=0;k<poly.size();++k){Point a=poly[k],b=poly[(k+1)%poly.size()];float cross=a.x*b.y-b.x*a.y;area+=cross;center.x+=(a.x+b.x)*cross;center.y+=(a.y+b.y)*cross;}
            require(area>.001f,"Invalid glass fracture area.");center.x/=3*area;center.y/=3*area;Piece piece;piece.panel=panel;piece.area=area*.5f;piece.offset=PhVec3(center.x,center.y,0);piece.half=PhVec3(0,0,.04f);
            for(Point p:poly){PhVec3 v(p.x-center.x,p.y-center.y,0);piece.outline.push_back(v);piece.half.x=std::max(piece.half.x,fabsf(v.x));piece.half.y=std::max(piece.half.y,fabsf(v.y));}out.pieces.push_back(std::move(piece));
        }
    }
}
}
