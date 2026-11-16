// Plus and Max run physics at 120, 60 or 30 Hz depending on how long steps take.
// Steps start from the main loop, so a rate can be out of reach because of rendering
// even when the step itself is cheap. A step over budget drops the rate at once, as do
// a few late starts in a row; climbing back needs a second with both the step and the
// frame cheap enough for the faster rate, so the rate never flickers.
struct StepRate {
    unsigned tier=1,calm=0,late=0;
    double hertz()const{return tier==0?120:tier==1?60:30;}
    float seconds()const{return tier==0?1.f/120:tier==1?1.f/60:1.f/30;}
    void reset(){tier=1;calm=late=0;}
    void finished(double stepMS,double frameMS=0,double lateMS=0){
        while(tier<2 && stepMS>900/hertz()){++tier;calm=0;}
        late=lateMS>500/hertz()?late+1:0;
        if(late>=3 && tier<2){++tier;calm=late=0;}
        if(tier==0)return;
        calm=std::max(stepMS,frameMS)<400/hertz()?calm+1:0;
        if(calm>=unsigned(hertz())){--tier;calm=0;}
    }
};
