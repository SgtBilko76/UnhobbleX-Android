void houseFixtures(bool shadow){
    if(shadow)return;PhVec3 p=glass::houseCenter();
    // The edited island is approached from negative Z.
    auto sign=[&](float y,float z,const char* text,float size,Color tint){demoText(p+PhVec3(demoTextWidth(text,size)*.5f,y,z),text,size,tint,180);};
    sign(7.6f,-10.4f,"GLASS HOUSE",.9f,{.80f,.94f,.98f});
    sign(6.8f,-10.4f,"WALLS / ROOF / FLOOR - ALL SHATTERABLE",.3f,{.50f,.78f,.86f});
    sign(4.3f,-2.3f,"EMPTY GLASS TANK",.26f,{.55f,.92f,.86f});
}
