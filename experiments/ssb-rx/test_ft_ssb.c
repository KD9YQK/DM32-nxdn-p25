// SPDX-License-Identifier: GPL-3.0-or-later
#include "ssb_rx.h"
#include "../signal-tools/ft_frame.c"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// Frozen Gray-coded data tones for two 13-character free-text messages.
// Base 42, optional FT4 whitening, CRC14, parity solved over GF(2) using
// this fork's check matrix. These are loopback fixtures, not air captures.
static const char *messages[]={"WG5EEK USB 73","WG5EEK LSB 73"};
static const char *data[]={
    "2233102504233311326127100047001440613443607304732305511667",
    "2233102504231776064343100107613302122303060602736330172467",
    "031212203111332101100002021220031213032111311013001132333010023011320020122202333333301",
    "031212203111332101021212132312310213033311020133203231313210302233331020322312010231301",
};

static uint32_t seed;
static double noise(void)
{
    seed=1664525u*seed+1013904223u;
    return ((int)(seed>>16)-32768)/256.0;
}

static void exercise(ft_mode_t mode,bool lower,bool wanted,unsigned offset)
{
    const double tau=6.283185307179586;
    const unsigned tones=mode==FT_MODE_8?8:4;
    const unsigned count=tones==8?79:105;
    const int trim=lower?-120:120;
    ft_auto_rx_t rx={0};
    ssb_rx filter;
    seed=123456;
    assert(ssb_init(&filter,lower,trim));
    assert(ft_auto_start_mode(&rx,mode,0,4));
    unsigned n=rx.length,index=0,decoded=0;
    double phase[2]={0};
    // Leave a non-integral number of symbols before acquisition.
    unsigned start=2*n+n*offset/16;
    for(unsigned t=0;t<start+(count+2)*n;t++){
        double i=noise(),q=noise();
        if(t>=start && t<start+count*n){
            int sync=ff_sync(tones,(t-start)/n);
            for(unsigned b=0;b<2;b++){
                const char *seq=data[(tones==8?0:2)+b];
                int k=sync==-1?seq[index]-'0':sync<0?0:sync;
                double amp=b==lower?(wanted?6000:0):12000;
                i+=amp*cos(phase[b]);
                q+=amp*sin(phase[b]);
                phase[b]+=tau*(trim+(b?-1:1)*(1500.0+k*8000.0/n))/8000;
            }
            if(sync==-1 && (t-start+1)%n==0)index++;
        }
        int16_t pcm=ssb_sample(&filter,lround(i),lround(q));
        if(t>=96 && ft_auto_feed(&rx,pcm)==FF_READY){
            char msg[25];
            ft_msg_kind kind=ft_adaptive_message(&rx.rx.frame,msg,12);
            if(kind!=FT_MSG_INVALID){
                assert(kind==FT_MSG_TEXT);
                assert(!strcmp(msg,messages[lower]));
                decoded++;
            }
        }
    }
    assert(index==strlen(data[tones==8?0:2]));
    assert(decoded==(unsigned)wanted);
}

int main(void)
{
    const ft_mode_t modes[]={FT_MODE_8,FT_MODE_4,FT_MODE_2};
    for(unsigned m=0;m<3;m++)
        for(unsigned side=0;side<2;side++)
            for(unsigned signal=0;signal<2;signal++)
                for(unsigned j=0;j<16;j++)exercise(modes[m],side,signal,j);
    puts("FT8, FT4, FT2 USB and LSB loopback passed across 16 offsets (96 messages and 96 image-only controls)");
}
