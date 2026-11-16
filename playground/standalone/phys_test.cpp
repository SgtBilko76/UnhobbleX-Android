// Checks the project-owned math types without any physics runtime.
#include "phys.h"
#include <cstdio>
#include <cstdlib>
static void check(bool ok,const char* name){if(!ok){printf("FAILED: %s\n",name);exit(1);}}
static bool near(const PhVec3& a,const PhVec3& b){return (a-b).magnitude()<1e-5f;}
int main(){
    PhVec3 a(1,2,3),b(4,5,6);
    check(a.dot(b)==32,"dot");
    check(near(PhVec3(1,0,0).cross(PhVec3(0,1,0)),PhVec3(0,0,1)),"right-handed cross");
    PhVec3 n(3,0,4);check(n.normalize()==5 && near(n,PhVec3(.6f,0,.8f)),"normalize");
    PhVec3 zero;check(zero.normalize()==0 && zero==PhVec3(),"zero normalize");
    PhVec3 bad(0,NAN,0);check(!bad.isFinite() && a.isFinite(),"isFinite");

    // A 90-degree turn about Y: local +X points along world -Z.
    PhMat34 pose;pose.M.setColumn(0,PhVec3(0,0,-1));pose.M.setColumn(1,PhVec3(0,1,0));pose.M.setColumn(2,PhVec3(1,0,0));pose.t=PhVec3(10,20,30);
    PhVec3 local(1,2,3),world=pose*local;
    check(near(world,PhVec3(13,22,29)),"local to world");
    check(near(pose%world,local),"world to local round trip");
    PhVec3 out;pose.multiplyByTranspose(world,out);check(near(out,local),"multiplyByTranspose matches %");
    pose.M.multiplyByTranspose(PhVec3(0,0,-1),out);check(near(out,PhVec3(1,0,0)),"direction to local ignores translation");

    float m[16];pose.getColumnMajor44(m);
    check(m[0]==0 && m[2]==-1 && m[8]==1 && m[12]==10 && m[14]==30 && m[15]==1,"column-major layout for OpenGL");
    PhMat34 back;back.setColumnMajor44(m);check(near(back*local,world),"column-major round trip");
    float rows[9]={0,0,1, 0,1,0, -1,0,0};PhMat33 r;r.setRowMajor(rows);check(near(r*PhVec3(1,0,0),PhVec3(0,0,-1)),"row-major input");
    puts("Phys math test passed.");return 0;
}
