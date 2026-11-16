// First-person controls and deterministic nozzle input. No desktop input or SDK
// calls here: the UI publishes a Shot with each fixed CPU simulation step.
namespace watergun {
constexpr float eyeHeight=3.0f,jetSpeed=24.0f;
enum class Ammo {Ball,Explosive,Water,Implosion,Ice,Vacuum,Count};
inline const char* ammoName(Ammo ammo){return ammo==Ammo::Ball?"BALLS":ammo==Ammo::Explosive?"EXPLOSIVE":ammo==Ammo::Water?"WATER":ammo==Ammo::Ice?"ICE":ammo==Ammo::Vacuum?"VACUUM / BLOW":"GRENADE";}
// Implosion is the grenade ammo: it throws a gravity bomb, and `bomb` below says which of the five.
struct Shot { bool firing=false;PhVec3 origin{0,0,0},direction{0,0,-1};Ammo ammo=Ammo::Water;unsigned bomb=0;
    bool viewRay=false;PhVec3 eye{0,0,0},look{0,0,-1};bool playerPresent=false,throwBall=false,throwGrenade=false,use=false,blowing=false;float strength=1.f;
    bool hasPrevious=false;PhVec3 previousOrigin{0,0,0},previousDirection{0,0,-1};float aheadSeconds=0; };
inline PhVec3 closestPoint(PhVec3 p,PhVec3 a,PhVec3 b,PhVec3 c){
    PhVec3 ab=b-a,ac=c-a,ap=p-a;float d1=ab.dot(ap),d2=ac.dot(ap);
    if(d1<=0 && d2<=0)return a;
    PhVec3 bp=p-b;float d3=ab.dot(bp),d4=ac.dot(bp);if(d3>=0 && d4<=d3)return b;
    float vc=d1*d4-d3*d2;if(vc<=0 && d1>=0 && d3<=0)return a+ab*(d1/(d1-d3));
    PhVec3 cp=p-c;float d5=ab.dot(cp),d6=ac.dot(cp);if(d6>=0 && d5<=d6)return c;
    float vb=d5*d2-d1*d6;if(vb<=0 && d2>=0 && d6<=0)return a+ac*(d2/(d2-d6));
    float va=d3*d6-d5*d4;if(va<=0 && d4-d3>=0 && d5-d6>=0)return b+(c-b)*((d4-d3)/(d4-d3+d5-d6));
    float inverse=1/(va+vb+vc);return a+ab*(vb*inverse)+ac*(vc*inverse);
}
inline bool raycast(const RabbitMesh& mesh,PhVec3 eye,PhVec3 direction,PhVec3& hit,bool ground=true){
    float nearest=60;bool found=false;
    if(ground && direction.y<-0.0001f){float t=-eye.y/direction.y;if(t>0 && t<nearest){nearest=t;found=true;}}
    for(size_t i=0;i<mesh.indices.size();i+=3){
        PhVec3 a=mesh.vertices[mesh.indices[i]],e1=mesh.vertices[mesh.indices[i+1]]-a,e2=mesh.vertices[mesh.indices[i+2]]-a;
        PhVec3 h=direction.cross(e2);float determinant=e1.dot(h);if(fabsf(determinant)<1e-7f)continue;
        PhVec3 s=eye-a;float inverse=1/determinant,u=inverse*s.dot(h);if(u<0 || u>1)continue;
        PhVec3 q=s.cross(e1);float v=inverse*direction.dot(q);if(v<0 || u+v>1)continue;
        float t=inverse*e2.dot(q);if(t>0.02f && t<nearest){nearest=t;found=true;}
    }
    hit=eye+direction*nearest;return found;
}
struct Player {
    PhVec3 position{8,eyeHeight,11},lower{0,0,0},upper{0,0,0};
    float yaw=-0.6287963f,pitch=-0.03f,vertical=0,bob=0,deepFloorTimer=-1;
    bool forward=false,back=false,left=false,right=false,sprint=false,fire=false,throwBall=false,blow=false,altPose=false,loadedBlow=false;
    PhVec3 direction()const{return {cosf(pitch)*sinf(yaw),sinf(pitch),-cosf(pitch)*cosf(yaw)};}
    PhVec3 side()const{return {cosf(yaw),0,sinf(yaw)};}
    PhVec3 up()const{return side().cross(direction());}
    void clear(){forward=back=left=right=sprint=fire=throwBall=blow=altPose=loadedBlow=false;}
    void reset(const RabbitMesh& mesh){
        position=PhVec3(8,eyeHeight,11);yaw=-0.6287963f;pitch=-0.03f;vertical=bob=0;deepFloorTimer=-1;clear();
        lower=PhVec3(1e10f,1e10f,1e10f);upper=PhVec3(-1e10f,-1e10f,-1e10f);
        for(auto p:mesh.vertices){lower.min(p);upper.max(p);}
    }
    void look(float dx,float dy){yaw=std::remainder(yaw+dx*0.0024f,6.2831853f);pitch=std::clamp(pitch-dy*0.0024f,-1.48f,1.48f);}
    bool key(unsigned key,bool down){switch(key){
        case 'W':forward=down;break;case 'S':back=down;break;case 'A':left=down;break;case 'D':right=down;break;
        case VK_SHIFT:sprint=down;break;default:return false;}return true;}
    void jump(){if(position.y<=eyeHeight+0.001f)vertical=6;}
    void collide(const RabbitMesh& mesh){
        constexpr float radius=.38f;
        if(position.x<lower.x-radius || position.x>upper.x+radius || position.z<lower.z-radius || position.z>upper.z+radius)return;
        for(int pass=0;pass<2;++pass)for(float height:{.45f,1.35f,2.35f}){
            PhVec3 center=position+PhVec3(0,height-eyeHeight,0);
            for(size_t i=0;i<mesh.indices.size();i+=3){
                const PhVec3& a=mesh.vertices[mesh.indices[i]];const PhVec3& b=mesh.vertices[mesh.indices[i+1]];const PhVec3& c=mesh.vertices[mesh.indices[i+2]];
                if(center.x+radius<std::min({a.x,b.x,c.x}) || center.x-radius>std::max({a.x,b.x,c.x}) ||
                    center.y+radius<std::min({a.y,b.y,c.y}) || center.y-radius>std::max({a.y,b.y,c.y}) ||
                    center.z+radius<std::min({a.z,b.z,c.z}) || center.z-radius>std::max({a.z,b.z,c.z}))continue;
                PhVec3 p=closestPoint(center,a,b,c);
                PhVec3 difference=center-p;difference.y=0;float horizontal=difference.magnitudeSquared();
                float dy=center.y-p.y,reach=radius*radius-dy*dy;
                if(reach>0 && horizontal<reach && horizontal>1e-10f){
                    PhVec3 correction=difference*(sqrtf(reach/horizontal)-1);position+=correction;center+=correction;
                }
            }
        }
    }
    void advance(float elapsed,const RabbitMesh& mesh){
        float seconds=std::clamp(elapsed,0.f,.05f);PhVec3 move=side()*float(int(right)-int(left));
        move+=PhVec3(sinf(yaw),0,-cosf(yaw))*float(int(forward)-int(back));
        if(move.magnitudeSquared()>0){move.normalize();float length=seconds*(sprint?18.f:9.f);unsigned steps=unsigned(ceilf(length/.15f));
            for(unsigned i=0;i<steps;++i){position+=move*(length/steps);collide(mesh);}bob+=length*2;}
        if(position.y>eyeHeight || vertical>0){vertical-=worldGravity*seconds;position.y+=vertical*seconds;
            if(position.y<eyeHeight){position.y=eyeHeight;vertical=0;}}
    }
};
inline Shot aim(const Player& player,const RabbitMesh& mesh,bool firing,Ammo ammo=Ammo::Water,PhVec3 muzzle=PhVec3(.44f,-.29f,-1.35f),float strength=1.f,PhVec3 muzzleDirection=PhVec3(0,0,0)){
    Shot shot;shot.firing=firing;shot.ammo=ammo;shot.strength=strength;if(!firing)return shot;
    shot.viewRay=true;shot.eye=player.position;shot.look=player.direction();
    shot.origin=player.position-player.direction()*muzzle.z+player.side()*muzzle.x+player.up()*muzzle.y;
    if(muzzleDirection.magnitudeSquared()>1e-8f){shot.direction=player.side()*muzzleDirection.x+player.up()*muzzleDirection.y-player.direction()*muzzleDirection.z;
        shot.direction.normalize();shot.look=shot.direction;shot.viewRay=false;return shot;}
    PhVec3 target;raycast(mesh,player.position,player.direction(),target);
    // Converge the visible nozzle on the crosshair; gravity bends water naturally.
    PhVec3 delta=target-shot.origin;delta.normalize();shot.direction=delta;return shot;
}
inline unsigned particles(const Shot& shot,Particle* destination,unsigned available,unsigned capacity,unsigned flow=1){
    if(!shot.firing || shot.ammo!=Ammo::Water)return 0;
    unsigned amount=std::min(available,std::clamp((capacity/6000u)*9u,9u,27u)*flow);
    const float speed=jetSpeed*std::clamp(shot.strength,.5f,2.f);
    for(unsigned i=0;i<amount;++i){Particle p{};
        // Between steps the muzzle swept from its last position; water leaves along that
        // path, and what left earlier has already travelled, so the jet stays one ribbon.
        const float along=(float(i)+1)/float(amount);PhVec3 origin=shot.origin,direction=shot.direction;float travelled=speed*shot.aheadSeconds;
        if(shot.hasPrevious){origin=shot.previousOrigin+(shot.origin-shot.previousOrigin)*along;direction=shot.previousDirection+(shot.direction-shot.previousDirection)*along;direction.normalize();travelled+=speed*(1-along)/60.f;}
        PhVec3 right=direction.cross(PhVec3(0,1,0));
        if(right.magnitudeSquared()<.001f)right=PhVec3(1,0,0);else right.normalize();PhVec3 up=right.cross(direction);
        float x=(float(i%3)-1)*.14f,y=(float((i/3)%3)-1)*.14f;
        p.position=origin+right*x+up*y+direction*(-.20f+float(i/9)*.20f+travelled);p.visualScale=.05f;
        p.velocity=direction*speed;p.life=6;destination[i]=p;
    }
    return amount;
}
} // namespace watergun
