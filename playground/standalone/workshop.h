// The Workshop: a shelving warehouse east of the open floor, ported from the
// "Workshop - AO comparison scene" page. The layout is that page's own generator
// and seed, so every shelf, pallet, bench and box stands where it does there.
// The page works in metres; the world's units are 1.75 per metre (3-unit eye).
namespace workshop {
constexpr int Station=19; // Box::demo tag for everything in the hall
constexpr float scale=1.75f;
// Hall interior in page metres: 24 x 24 on the floor, 6 high, walls 0.4 thick.
constexpr float halfRoom=12,wallHeight=6,wallThick=.4f;
// The bridge arrives at the open west side, centred on the aisle between rows 3 and 4.
constexpr float doorLocalZ=.3f,bridgeZ=51;
constexpr float originX=151,originZ=bridgeZ-doorLocalZ*scale;
inline PhVec3 world(float x,float y,float z){return {originX+x*scale,y*scale,originZ+z*scale};}
inline float westOuter(){return originX-(halfRoom+wallThick)*scale;}
inline float westInner(){return originX-halfRoom*scale;}
// Hall bounds with the walls, plus a margin for blasts at the walls.
inline bool nearHall(PhVec3 p,float margin=0){
    const float r=(halfRoom+wallThick)*scale+margin;
    return p.x>originX-r && p.x<originX+r && p.z>originZ-r && p.z<originZ+r && p.y>-2-margin && p.y<wallHeight*scale+8+margin;
}
inline bool inside(PhVec3 p){const float r=halfRoom*scale;return p.x>originX-r && p.x<originX+r && p.z>originZ-r && p.z<originZ+r;}

enum Role:unsigned char {None,Floor,Wall,Upright,Deck,Beam,Pallet,Bench,Crate,Chunk};
inline bool structural(unsigned char r){return r>=Upright && r<=Bench;}
inline bool steel(unsigned char r){return r==Upright || r==Beam || r==Deck;}
// Mass per unit volume: light boxes, heavy steel.
inline float density(unsigned char r){return r==Crate?70.f:r==Chunk?45.f:steel(r)?420.f:200.f;}
inline int pack(float r,float g,float b){auto c=[](float v){return int(std::clamp(v,0.f,1.f)*255.f+.5f);};return (c(r)<<16)|(c(g)<<8)|c(b);}
inline void unpack(int t,float& r,float& g,float& b){r=float((t>>16)&255)/255.f;g=float((t>>8)&255)/255.f;b=float(t&255)/255.f;}
// One solid in world units. Rows and slots let a fallen upright take its bays with it:
// uprights use their post index, decks and beams their bay, benches and pallets their own number.
struct Part {PhVec3 center,half;int tint=0;Role role=None;short row=-1,slot=-1;unsigned char level=0;};

// The page's seeded generator (mulberry32, seed 1337), bit for bit.
struct Mulberry {
    uint32_t n;
    double next(){n+=0x6D2B79F5u;uint32_t e=(n^(n>>15))*(1u|n);e=(e+(e^(e>>7))*(61u|e))^e;return double(e^(e>>14))/4294967296.0;}
    double range(double a,double b){return a+(b-a)*next();}
};
inline const std::vector<Part>& layout(){
    static std::vector<Part> parts;if(!parts.empty())return parts;
    Mulberry rng{1337};
    auto add=[&](double x,double y,double z,double w,double h,double d,const float* c,Role role,int row=-1,int slot=-1,int level=0){
        Part p;p.center=world(float(x),float(y),float(z));p.half=PhVec3(float(w),float(h),float(d))*(scale*.5f);p.tint=pack(c[0],c[1],c[2]);p.role=role;
        p.row=short(row);p.slot=short(slot);p.level=(unsigned char)level;parts.push_back(p);};
    const float upright[3]={.66f,.70f,.77f},beam[3]={.58f,.61f,.68f},deck[3]={.84f,.85f,.87f},pallet[3]={.78f,.72f,.62f},benchTop[3]={.72f,.64f,.50f};
    // The page's grey box tone (n, e) becomes kraft card with the same variation.
    auto box=[&](float* c){double n=rng.range(.8,.96),e=rng.range(-.02,.03);c[0]=float(.86*(n+e));c[1]=float(.66*(n+e*.4));c[2]=float(.44*(n-e));};
    float c[3];
    // Hall: the floor slab and three walls; the west side, facing the bridge, is open.
    {const float h=(halfRoom+wallThick)*scale,floorTone[3]={.62f,.63f,.65f};Part f;f.center=PhVec3(originX,-.4f,originZ);f.half=PhVec3(h,.4f,h);f.tint=pack(floorTone[0],floorTone[1],floorTone[2]);f.role=Floor;parts.push_back(f);}
    const float wallTone[3]={.86f,.87f,.88f};
    auto wall=[&](double x,double z,double hx,double hz){add(x,wallHeight*.5,z,hx*2,wallHeight,hz*2,wallTone,Wall);};
    const double t=wallThick,r=halfRoom;
    wall(0,-r-t/2,r+t,t/2);wall(0,r+t/2,r+t,t/2);wall(r+t/2,0,t/2,r+t);
    // Shelving rows: eight 2.4 m bays, four levels, boxes on every deck.
    const double levels[4]={.25,1.45,2.65,3.85};
    auto shelves=[&](int row,double cx,double cz,int bays,double bay,double depth,double height){
        double o=cx-bays*bay/2,post=.07;
        for(int l=0;l<=bays;++l){double x=o+l*bay;add(x,height/2,cz-depth/2,post,height,post,upright,Upright,row,l);add(x,height/2,cz+depth/2,post,height,post,upright,Upright,row,l);}
        for(int l=0;l<bays;++l){double x=o+(l+.5)*bay;
            for(int u=0;u<4;++u){double d=levels[u];
                add(x,d,cz,bay-post,.04,depth-post,deck,Deck,row,l,u);
                add(x,d-.07,cz-depth/2,bay-post,.1,.045,beam,Beam,row,l,u);add(x,d-.07,cz+depth/2,bay-post,.1,.045,beam,Beam,row,l,u);
                double room=(u+1<4?levels[u+1]-.1:height)-d-.04;
                if(rng.next()<.12)continue;
                int count=rng.next()<.5?3:2;double span=bay-.2,cell=span/count;
                for(int p=0;p<count;++p){
                    if(rng.next()<.1)continue;
                    double w=cell*rng.range(.62,.95),deep=rng.range(.42,depth-.14),h=std::min(room-.05,rng.range(.28,.95));
                    double ax=x-span/2+cell*(p+.5)+rng.range(-1,1)*(cell-w)*.5,az=cz+rng.range(-1,1)*(depth-.1-deep)*.5;
                    box(c);add(ax,d+.02+h/2,az,w,h,deep,c,Crate);
                    if(h<room*.45 && rng.next()<.45){double g=std::min(room-h-.08,rng.range(.22,.4));
                        if(g>.15){double nx=ax+rng.range(-.05,.05),nw=w*rng.range(.6,.9),nd=deep*rng.range(.6,.9);box(c);add(nx,d+.02+h+g/2,az,nw,g,nd,c,Crate);}}
                }
            }
        }
    };
    const double rows[5]={-8.2,-4.8,-1.4,2,5.4};
    for(int i=0;i<5;++i)shelves(i,0,rows[i],8,2.4,.9,4.3);
    // Pallets of stacked boxes. The page leaves gaps between layers; here each box
    // stands on whatever is under it, so nothing floats when the stack wakes.
    int palletIndex=0;
    auto stack=[&](double x,double z,double w,double d){
        int id=palletIndex++;add(x,.07,z,w,.14,d,pallet,Pallet,200+id,0);
        int nx=std::max(1,int(std::lround(w/.55))),nz=std::max(1,int(std::lround(d/.5))),layers=1+int(rng.next()*3);
        std::vector<double> top(size_t(nx*nz),.14);
        for(int o=0;o<layers;++o){double h=rng.range(.3,.5);
            for(int a=0;a<nx;++a)for(int b=0;b<nz;++b){if(o>0 && rng.next()<.3)continue;double& base=top[size_t(a*nz+b)];
                box(c);add(x-w/2+(a+.5)*(w/nx),base+h/2,z-d/2+(b+.5)*(d/nz),w/nx*.94,h,d/nz*.94,c,Crate);base+=h;}}
    };
    const double palletX[6]={-9,-6,-3,.5,4,7.5};
    for(int i=0;i<6;++i)stack(palletX[i],9.2+(i%2)*.3,1.2,.8);
    stack(-10.4,6.5,1.2,.8);stack(10.4,7,1.2,.8);
    // Two workbenches, each with a box or two on top.
    int benchIndex=0;
    auto bench=[&](double x,double z){int id=100+benchIndex++;
        add(x,.9,z,2.2,.06,.8,benchTop,Bench,id,0);
        for(int sx:{-1,1})for(int sz:{-1,1})add(x+sx,.44,z+sz*.34,.06,.88,.06,upright,Bench,id,0);
        add(x,.3,z,2,.04,.7,deck,Bench,id,0);
        box(c);add(x-.5,1.2,z,.5,.54,.4,c,Crate);box(c);add(x+.4,1.06,z+.1,.4,.26,.3,c,Crate);
    };
    bench(10.2,-10.8);bench(-10.2,-10.8);
    // Loose boxes along the side walls. The page lets two of them share a spot;
    // a later one is set squarely on top of an earlier one it would overlap.
    std::vector<size_t> floorBoxes;
    for(int n=0;n<14;++n){double z=rows[n%5],side=n%2?1:-1,w=rng.range(.4,.8),h=rng.range(.3,.7),d=rng.range(.4,.7);
        double x=side*(11-rng.range(0,.4)),zz=z+rng.range(-.3,.3),base=0;PhVec3 at=world(float(x),0,float(zz)),half=PhVec3(float(w),float(h),float(d))*(scale*.5f);
        for(size_t i:floorBoxes){const Part& o=parts[i];if(fabsf(o.center.x-at.x)<o.half.x+half.x && fabsf(o.center.z-at.z)<o.half.z+half.z && (o.center.y+o.half.y)/scale>base){
            base=(o.center.y+o.half.y)/scale;x=(o.center.x-originX)/scale;zz=(o.center.z-originZ)/scale;}}
        box(c);floorBoxes.push_back(parts.size());add(x,base+h/2,zz,w,h,d,c,Crate);}
    return parts;
}

// Visual-only particles: dust, smoke, fire, sparks and card flecks. The simulation
// thread moves them; the renderer draws a copied snapshot.
enum PuffKind:unsigned char {Dust,Smoke,Fire,Flash,Spark,Fleck};
struct Puff {PhVec3 position,velocity;float age=0,life=1,size=.3f,grow=0,angle=0,spin=0;float r=1,g=1,b=1,a=1;PuffKind kind=Dust;bool resting=false;};
}
