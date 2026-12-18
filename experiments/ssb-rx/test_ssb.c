// SPDX-License-Identifier: MIT
#include "ssb_rx.h"
#include <math.h>
#include <stdio.h>
#include <assert.h>
static double tone(bool lower,int offset,int hz)
{
    ssb_rx s;
    assert(ssb_init(&s,lower,offset));
    double energy=0,x=0,y=0;
    for(int n=0;n<8160;n++){
        double t=6.283185307179586*n/8000;
        double v=ssb_sample(&s,lround(12000*cos(t*(hz+offset))),lround(12000*sin(t*(hz+offset))));
        if(n>=160){energy+=v*v;x+=v*cos(t*hz);y+=v*sin(t*hz);}
    }
    if(energy>1e10)assert(2*(x*x+y*y)/(8000*energy)>.9999);
    return sqrt(energy/4000);
}
int main(void)
{
    double worst=200;
    ssb_rx s;
    assert(!ssb_init(&s,0,1)&&!ssb_init(&s,0,810));
    assert(ssb_init(&s,0,0));
    for(int i=0;i<200;i++)assert(!ssb_sample(&s,0,0));
    for(int mode=0;mode<2;mode++){
        int sign=mode?-1:1;
        for(int f=500;f<=2800;f+=100){
            int tune=(f%300-100)*5;
            double pass=tone(mode,tune,sign*f),reject=tone(mode,tune,-sign*f);
            assert(pass>11600 && pass<12400);
            double db=20*log10(pass/(reject+1e-6));
            assert(db>45);
            if(db<worst)worst=db;
        }
        assert(tone(mode,0,sign*3400)<60);
    }
    printf("48 tone pairs, worst image rejection %.1f dB, state %zu B\n",worst,sizeof s);
}
