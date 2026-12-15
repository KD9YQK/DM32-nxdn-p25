/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Explicit POCSAG assembly, 7-bit alpha or 4-bit numeric characters LSB first
 * across 20-bit payload words (ITU-R M.584-2). Caller selects interpretation; function bits
 * alone are not a reliable indication of message encoding. RX only.
 * A bad word or sync loss closes the message as incomplete, not as valid text.
 */
#include "pocsag_pcm.c"
enum { PM_MAX = 80 };
typedef struct {
    uint32_t capcode;
    uint8_t function, length, partial, bits;
    bool active, truncated, damaged, numeric;
    char text[PM_MAX+1];
} pm_t;
typedef void (*pm_emit_t)(void *, const pm_t *);
static void pm_finish(pm_t *m, bool damaged, pm_emit_t emit, void *ctx)
{
    if(!m->active)return;
    m->damaged |= damaged;
    if(m->numeric)while(m->length && m->text[m->length-1u]==32)m->text[--m->length]=0;
    if(emit)emit(ctx,m);
    m->active=false;
}
bool pm_set_numeric(pm_t *m,bool numeric)
{
    if(!m||m->active)return false;
    m->numeric=numeric;return true;
}
void pm_gap(pm_t *m,pm_emit_t emit,void *ctx){pm_finish(m,true,emit,ctx);}
void pm_event(pm_t *m,const ps_event_t *e,pm_emit_t emit,void *ctx)
{
    switch(e->kind){
    case PS_ADDRESS:
        pm_finish(m,false,emit,ctx);
        *m=(pm_t){.numeric=m->numeric};m->active=true;m->capcode=e->data;m->function=e->function;
        break;
    case PS_MESSAGE:
        if(!m->active)break;
        for(int i=19;i>=0;--i){
            m->partial|=(uint8_t)(((e->data>>i)&1u)<<m->bits++);
            if(m->bits!=(m->numeric?4u:7u))continue;
            unsigned c=m->partial;m->bits=m->partial=0;
            if(m->numeric)c=(unsigned char)"0123456789*U -)("[c];
            else {
                /* NUL and EOT are padding/control, not printable text. */
                if(c==0||c==4)continue;
                if(c==10||c==13)c=' ';
                if(c<32||c>126)c='?';
            }
            if(m->length<PM_MAX){m->text[m->length++]=(char)c;m->text[m->length]=0;}
            else m->truncated=true;
        }
        break;
    case PS_IDLE_WORD:pm_finish(m,false,emit,ctx);break;
    case PS_LOST:case PS_BAD_WORD:pm_finish(m,true,emit,ctx);break;
    default:break; /* periodic batch sync is not a message boundary */
    }
}
#ifdef PM_SELFTEST
#include <assert.h>
#include <stdio.h>
#include <string.h>
static pm_t last;static unsigned calls;
static void got(void *ctx,const pm_t *m){(void)ctx;last=*m;++calls;}
static void event(pm_t *m,ps_kind_t k,uint32_t data,unsigned fn){ps_event_t e={.kind=k,.data=data,.function=fn};pm_event(m,&e,got,0);}
/* Independent bit packer: serialize chars LSB first, payload MSB first. */
static void message(pm_t *m,const char *s){unsigned bits=0;uint32_t w=0;for(;*s;++s)for(unsigned i=0;i<7;++i){w=(w<<1)|(((unsigned char)*s>>i)&1u);if(++bits==20){event(m,PS_MESSAGE,w,0);event(m,PS_LOCK,0,0);bits=0;w=0;}}if(bits)event(m,PS_MESSAGE,w<<(20-bits),0);}
static uint32_t enc(uint32_t data){uint32_t w=data<<11,v=w>>1;for(int i=30;i>=10;--i)if(v&(1u<<i))v^=0x769u<<(i-10);w|=v<<1;unsigned p=0;for(uint32_t x=w;x;x>>=1)p^=x&1u;return w|p;}
static uint8_t stream[2400];static unsigned n;
static void append(uint32_t w){for(int i=31;i>=0;--i)stream[n++]=(w>>i)&1u;}
int main(void){pm_t m={0};event(&m,PS_MESSAGE,0xfffff,0);assert(!calls);
    event(&m,PS_ADDRESS,123456,3);message(&m,"HELLO WORLD");event(&m,PS_IDLE_WORD,0,0);assert(calls==1&&!last.damaged&&!last.truncated&&last.capcode==123456&&last.function==3&&!strcmp(last.text,"HELLO WORLD"));
    event(&m,PS_ADDRESS,1,0);message(&m,"AB\nCD");event(&m,PS_BAD_WORD,0,0);assert(calls==2&&last.damaged&&!strcmp(last.text,"AB CD"));event(&m,PS_MESSAGE,0,0);event(&m,PS_IDLE_WORD,0,0);assert(calls==2);
    char longmsg[121];memset(longmsg,'X',120);longmsg[120]=0;event(&m,PS_ADDRESS,2,1);message(&m,longmsg);event(&m,PS_ADDRESS,3,2);assert(calls==3&&last.truncated&&last.length==80&&last.text[80]==0);pm_gap(&m,got,0);assert(calls==4&&last.damaged&&last.capcode==3);pm_gap(&m,got,0);assert(calls==4);
    const char *txt="TEST 123";uint32_t words[4]={0};unsigned pos=0;for(unsigned j=0;txt[j];++j)for(unsigned i=0;i<7;++i){words[pos/20]|=((uint32_t)(txt[j]>>i)&1u)<<(19-pos%20);++pos;}
    for(unsigned i=0;i<576;++i)stream[n++]=i&1u;
    append(PS_SYNC);append(enc((0x12345u<<2)|3u));
    for(unsigned i=0;i<3;++i)append(enc(0x100000u|words[i])^(i==1?0x81u:0));
    for(unsigned i=4;i<16;++i)append(PS_IDLE);
    unsigned cases=0,rates[]={512,1200,2400};for(unsigned r=0;r<3;++r)for(unsigned inv=0;inv<2;++inv){pc_rx_t rx;assert(pc_reset(&rx,rates[r],0,700));m=(pm_t){0};calls=0;uint32_t rng=7;for(uint32_t t=0;t/8000u<n;t+=rates[r]){rng=rng*1664525u+1013904223u;int16_t x=(int16_t)(((stream[t/8000u]^inv)?8000:-8000)+(int)(rng>>16)%601-300);ps_event_t e;if(pc_feed(&rx,x,&e)!=PS_NONE)pm_event(&m,&e,got,0);}assert(calls==1&&!last.damaged&&!last.truncated&&last.capcode==(0x12345u<<3)&&!strcmp(last.text,txt));++cases;}
    /* Independent numeric packing using ITU bit order and all 16 symbols.
     * Use numeric codes directly rather than the receiver's lookup table. */
    m=(pm_t){0};calls=0;assert(pm_set_numeric(&m,true));
    event(&m,PS_ADDRESS,7,0);assert(!pm_set_numeric(&m,false));
    for(unsigned j=0;j<20;j+=5){uint32_t w=0;for(unsigned k=0;k<5;++k){unsigned d=j+k<16?j+k:12;for(unsigned b=0;b<4;++b)w=(w<<1)|((d>>b)&1u);}event(&m,PS_MESSAGE,w,0);}
    event(&m,PS_IDLE_WORD,0,0);assert(calls==1&&last.numeric&&!strcmp(last.text,"0123456789*U -)("));
    event(&m,PS_ADDRESS,8,0);event(&m,PS_MESSAGE,0,0);event(&m,PS_IDLE_WORD,0,0);assert(calls==2&&last.numeric&&!strcmp(last.text,"00000"));
    assert(pm_set_numeric(&m,false));event(&m,PS_ADDRESS,9,3);message(&m,"TEST");event(&m,PS_IDLE_WORD,0,0);assert(calls==3&&!last.numeric&&!strcmp(last.text,"TEST"));
    /* Numeric PCM: two words, a periodic sync in between, BCH correction. */
    n=0;for(unsigned i=0;i<576;++i)stream[n++]=i&1u;
    append(PS_SYNC);for(unsigned i=0;i<14;++i)append(PS_IDLE);
    append(enc((0x12345u<<2)|0u));
    uint32_t first=0,second=0;for(unsigned i=0;i<5;++i)for(unsigned b=0;b<4;++b){first=(first<<1)|((i>>b)&1u);second=(second<<1)|(((i+5u)>>b)&1u);}
    append(enc(0x100000u|first));append(PS_SYNC);append(enc(0x100000u|second)^0x81u);for(unsigned i=1;i<16;++i)append(PS_IDLE);
    unsigned numeric_cases=0;
    for(unsigned r=0;r<3;++r)for(unsigned inv=0;inv<2;++inv){pc_rx_t rx;assert(pc_reset(&rx,rates[r],0,700));m=(pm_t){0};assert(pm_set_numeric(&m,true));calls=0;uint32_t rng=7;for(uint32_t t=0;t/8000u<n;t+=rates[r]){rng=rng*1664525u+1013904223u;int16_t x=(int16_t)(((stream[t/8000u]^inv)?8000:-8000)+(int)(rng>>16)%601-300);ps_event_t e;if(pc_feed(&rx,x,&e)!=PS_NONE)pm_event(&m,&e,got,0);}assert(calls==1&&!last.damaged&&!last.truncated&&last.numeric&&last.capcode==((0x12345u<<3)|7u)&&!strcmp(last.text,"0123456789"));++numeric_cases;}
    printf("POCSAG alpha/numeric: %u alpha + %u numeric PCM streams, all numeric symbols, batch continuity and format selection passed; state %zu B\n",cases,numeric_cases,sizeof m);return 0;}
#endif
