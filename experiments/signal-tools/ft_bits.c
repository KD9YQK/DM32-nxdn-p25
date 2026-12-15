/* SPDX-License-Identifier: GPL-3.0-or-later */
/* FT8/FT4 soft symbol demapping and 77+14 bit CRC, MSB first.
 * Positive metric means bit 1; input tone energies must be comparable.
 * FT4 payload is still whitened at CRC validation time. No LDPC here. */
#include <stdint.h>
#include <stdbool.h>
static unsigned getbit(const uint8_t *p,unsigned i){return (p[i/8]>>(7-i%8))&1u;}
uint16_t ft_crc77(const uint8_t p[10])
{
    unsigned r=0;
    for(unsigned i=0;i<82;++i){unsigned top=(r>>13)^(i<77?getbit(p,i):0u);r=(r<<1)&0x3fffu;if(top)r^=0x2757u;}
    return (uint16_t)r;
}
bool ft_check91(const uint8_t p[12])
{
    unsigned got=0;for(unsigned i=77;i<91;++i)got=(got<<1)|getbit(p,i);
    return got==ft_crc77(p);
}
/* Extract a CRC-verified information word after LDPC correction.
 * FT4 whitening is removed only after checking the transmitted CRC.
 * This is not an LDPC decoder or a message unpacker. */
bool ft_payload77(const uint8_t info[12], bool ft4, uint8_t payload[10])
{
    static const uint8_t whitening[10]={
        0x4a,0x5e,0x89,0xb4,0xb0,0x8a,0x79,0x55,0xbe,0x28
    };
    if(!info||!payload||!ft_check91(info))return false;
    for(unsigned i=0;i<10;++i)
        payload[i]=(uint8_t)(info[i]^(ft4?whitening[i]:0u));
    payload[9]&=0xf8u;
    return true;
}
/* Decode type 0.0 free text (71-bit base-42 integer, 13 characters).
 * Bytewise long division avoids 128-bit arithmetic on the C-SKY target.
 * Input must already be CRC checked and, for FT4, dewhitened. */
bool ft_free_text(const uint8_t payload[10],char out[14])
{
    static const char alphabet[]=" 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ+-./?";
    if(!payload||!out)return false;
    for(unsigned i=71;i<77;++i)if(getbit(payload,i))return false;
    uint8_t work[9];
    for(unsigned i=0;i<9;++i)work[i]=(uint8_t)((payload[i]>>1)|(i?((payload[i-1]&1u)<<7):0u));
    char decoded[14];decoded[13]=0;
    for(unsigned pos=13;pos>0;--pos){
        unsigned rem=0;
        for(unsigned j=0;j<9;++j){
            unsigned n=rem*256u+work[j];
            work[j]=(uint8_t)(n/42u);rem=n%42u;
        }
        decoded[pos-1]=alphabet[rem];
    }
    for(unsigned j=0;j<9;++j)if(work[j])return false;
    for(unsigned j=0;j<14;++j)out[j]=decoded[j];
    return true;
}
/* Type 0.5 telemetry: 71 payload bits represented by 18 hexadecimal
 * digits, with the high digit restricted to 0..7. */
bool ft_telemetry(const uint8_t payload[10],char out[19])
{
    static const char hex[]="0123456789ABCDEF";
    if(!payload||!out)return false;
    unsigned type=0;
    for(unsigned i=71;i<77;++i)type=(type<<1)|getbit(payload,i);
    if(type!=40u)return false; /* n3=5, i3=0 */
    unsigned bit=0;
    for(unsigned j=0;j<18;++j){
        unsigned v=0;
        for(unsigned k=0;k<(j?4u:3u);++k)v=(v<<1)|getbit(payload,bit++);
        out[j]=hex[v];
    }
    out[18]=0;
    return true;
}
/* Standard four-character Maidenhead locator, encoded as 0..32399.
 * Values beyond that range encode reports or reserved fields, not grids. */
bool ft_grid4(unsigned value,char out[5])
{
    if(!out||value>=32400u)return false;
    out[3]=(char)('0'+value%10u);value/=10u;
    out[2]=(char)('0'+value%10u);value/=10u;
    out[1]=(char)('A'+value%18u);value/=18u;
    out[0]=(char)('A'+value);out[4]=0;
    return true;
}
/* Standard 28-bit base callsign. Tokens and hashed calls are deliberately
 * excluded: they need separate handling, not a fabricated callsign. */
bool ft_basecall(uint32_t value,char out[7])
{
    const uint32_t offset=2063592u+4194304u;
    static const char first[]=" 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    static const char second[]="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    static const char tail[]=" ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    if(!out||value<offset||value-offset>=37u*36u*10u*27u*27u*27u)return false;
    value-=offset;
    char call[7];call[6]=0;
    for(unsigned i=6;i>3;--i){call[i-1]=tail[value%27u];value/=27u;}
    call[2]=(char)('0'+value%10u);value/=10u;
    call[1]=second[value%36u];value/=36u;
    call[0]=first[value];
    unsigned lo=call[0]==' '?1u:0u,hi=6;
    while(hi>lo&&call[hi-1]==' ')--hi;
    for(unsigned i=lo;i<hi;++i)if(call[i]==' ')return false;
    for(unsigned i=lo;i<hi;++i)out[i-lo]=call[i];
    out[hi-lo]=0;
    return true;
}
/* Decode the standard 15-bit grid/report field. For grid locators the
 * separate reply bit represents an R prefix; for numeric reports it
 * represents an R acknowledgement. Reserved report values are rejected.
 * Maximum output: "R FN20" plus terminator. */
bool ft_report15(unsigned value,bool reply,char out[7])
{
    if(!out||value>32767u)return false;
    if(value<32400u){
        if(reply){out[0]='R';out[1]=' ';return ft_grid4(value,out+2);}
        return ft_grid4(value,out);
    }
    unsigned report=value-32400u;
    if(report==0u)return false;
    if(report==1u){out[0]=0;return true;}
    if(report>=2u&&report<=4u){
        const char *s=report==2u?"RRR":report==3u?"RR73":"73";
        unsigned i=0;do{out[i]=s[i];}while(s[i++]);return true;
    }
    /* Wire report is SNR + 35; conventional range -30..+49. */
    if(report<5u||report>84u)return false;
    int snr=(int)report-35;
    unsigned mag=(unsigned)(snr<0?-snr:snr),i=0;
    if(reply)out[i++]='R';
    out[i++]=snr<0?'-':'+';
    out[i++]=(char)('0'+mag/10u);
    out[i++]=(char)('0'+mag%10u);
    out[i]=0;
    return true;
}
/* Standard type 1/2 messages: two 28-bit calls, each with a suffix
 * flag, one reply flag, a 15-bit grid/report and a 3-bit type.
 * Resolve only base calls and the three fixed tokens; hashed calls
 * and directed CQ tokens need a separate resolver. */
static uint32_t ft_field(const uint8_t *p,unsigned first,unsigned width)
{
    uint32_t v=0;
    for(unsigned i=0;i<width;++i)v=(v<<1)|getbit(p,first+i);
    return v;
}
static bool ft_contact_call(uint32_t value,bool suffix,unsigned type,char out[9])
{
    if(value<3u){
        if(suffix)return false;
        const char *s=value==0?"DE":value==1?"QRZ":"CQ";
        unsigned i=0;do{out[i]=s[i];}while(s[i++]);
        return true;
    }
    if(!ft_basecall(value,out))return false;
    if(suffix){
        unsigned i=0;while(out[i])++i;
        out[i++]='/';out[i++]=type==1u?'R':'P';out[i]=0;
    }
    return true;
}
/* Output buffer: 8+1+8+1+6 characters and NUL. Failure leaves it intact. */
bool ft_contact77(const uint8_t payload[10],char out[25])
{
    if(!payload||!out)return false;
    unsigned type=ft_field(payload,74,3);
    if(type!=1u&&type!=2u)return false;
    char a[9],b[9],r[7];
    if(!ft_contact_call(ft_field(payload,0,28),getbit(payload,28)!=0,type,a)||
       !ft_contact_call(ft_field(payload,29,28),getbit(payload,57)!=0,type,b)||
       !ft_report15(ft_field(payload,59,15),getbit(payload,58)!=0,r))return false;
    unsigned n=0;
    for(unsigned j=0;a[j];++j)out[n++]=a[j];
    out[n++]=' ';
    for(unsigned j=0;b[j];++j)out[n++]=b[j];
    if(r[0]){
        out[n++]=' ';
        for(unsigned j=0;r[j];++j)out[n++]=r[j];
    }
    out[n]=0;
    return true;
}
/* Single entry point for corrected information words. Unsupported formats
 * and CRC failures never replace the previous displayed message.
 * Caller supplies 25 bytes; no persistent decoder storage. */
typedef enum { FT_MSG_INVALID, FT_MSG_TEXT, FT_MSG_TELEMETRY, FT_MSG_CONTACT } ft_msg_kind;
ft_msg_kind ft_decode91(const uint8_t info[12],bool ft4,char out[25])
{
    uint8_t payload[10];
    if(!out||!ft_payload77(info,ft4,payload))return FT_MSG_INVALID;
    unsigned type=ft_field(payload,74,3);
    if(type==1u||type==2u)
        return ft_contact77(payload,out)?FT_MSG_CONTACT:FT_MSG_INVALID;
    if(type!=0u)return FT_MSG_INVALID;
    unsigned subtype=ft_field(payload,71,3);
    if(subtype==0u)return ft_free_text(payload,out)?FT_MSG_TEXT:FT_MSG_INVALID;
    if(subtype==5u)return ft_telemetry(payload,out)?FT_MSG_TELEMETRY:FT_MSG_INVALID;
    return FT_MSG_INVALID;
}
/* Max-log energy difference, not a calibrated likelihood. Fixed shared
 * scale over a frame should be chosen by the caller, not per symbol. */
bool ft_soft_bits(const uint32_t *e,unsigned tones,unsigned shift,int8_t *out)
{
    static const uint8_t gray8[]={0,1,3,2,5,6,4,7};
    if(!e||!out||(tones!=4 && tones!=8)||shift>31)return false;
    unsigned bits=tones==8?3:2;
    for(unsigned b=0;b<bits;++b){uint32_t m[2]={0,0};
        for(unsigned k=0;k<tones;++k){unsigned v=(k>>(bits-1-b))&1u;uint32_t x=e[gray8[k]];if(x>m[v])m[v]=x;}
        uint32_t diff=(m[1]>m[0]?m[1]-m[0]:m[0]-m[1])>>shift;
        int8_t q=(int8_t)(diff>127?127:diff);out[b]=m[1]>=m[0]?q:-q;
    }
    return true;
}
#ifdef FT_BITS_SELFTEST
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void setbit(uint8_t *p,unsigned i,unsigned b){if(b)p[i/8]|=128u>>(i%8);else p[i/8]&=~(128u>>(i%8));}
/* Independent long division of 82 source bits followed by 14 zero bits. */
static unsigned reference(const uint8_t *p){uint8_t a[96]={0};for(unsigned i=0;i<77;++i)a[i]=getbit(p,i);for(unsigned i=0;i<82;++i)if(a[i])for(unsigned j=0;j<15;++j)a[i+j]^=(0x6757u>>(14-j))&1u;unsigned r=0;for(unsigned i=82;i<96;++i)r=(r<<1)|a[i];return r;}
int main(void){uint32_t rng=1;uint8_t p[12];unsigned cases=0;
    for(unsigned n=0;n<256;++n){memset(p,0,sizeof p);for(unsigned i=0;i<77;++i){rng=rng*1664525u+1013904223u;setbit(p,i,rng>>31);}unsigned r=ft_crc77(p);assert(r==reference(p));for(unsigned i=0;i<14;++i)setbit(p,77+i,(r>>(13-i))&1u);assert(ft_check91(p));++cases;
        for(unsigned i=0;i<91;++i){p[i/8]^=128u>>(i%8);assert(!ft_check91(p));p[i/8]^=128u>>(i%8);++cases;}
        p[11]^=31;assert(ft_check91(p));}
    /* Known FT4 whitening vector: a zero payload becomes the mask.
     * CRC is computed on the whitened information word. */
    uint8_t info[12]={0x4a,0x5e,0x89,0xb4,0xb0,0x8a,0x79,0x55,0xbe,0x28};
    uint8_t payload[10];
    unsigned crc=ft_crc77(info);
    for(unsigned i=0;i<14;++i)setbit(info,77+i,(crc>>(13-i))&1u);
    assert(ft_payload77(info,true,payload));
    for(unsigned i=0;i<10;++i)assert(payload[i]==0);
    assert(ft_payload77(info,false,payload));
    for(unsigned i=0;i<9;++i)assert(payload[i]==info[i]);
    assert(payload[9]==(info[9]&0xf8u));
    info[0]^=128;
    memset(payload,0xa5,sizeof payload);
    assert(!ft_payload77(info,true,payload));
    for(unsigned i=0;i<10;++i)assert(payload[i]==0xa5);
    /* Independent base-42 encoder using bytewise multiplication. */
    static const char alphabet[]=" 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ+-./?";
    const char *samples[]={"HELLO WORLD  ","CQ WG5EEK    ","?????????????","             ","0123456789+-."};
    for(unsigned n=0;n<sizeof samples/sizeof samples[0];++n){
        uint8_t value[9]={0},packed[10]={0};char decoded[14];
        for(unsigned i=0;i<13;++i){
            const char *found=strchr(alphabet,samples[n][i]);assert(found);
            unsigned carry=(unsigned)(found-alphabet);
            for(unsigned j=9;j>0;--j){unsigned v=value[j-1]*42u+carry;value[j-1]=(uint8_t)v;carry=v>>8;}
            assert(!carry);
        }
        for(unsigned j=0;j<9;++j)packed[j]=(uint8_t)((value[j]<<1)|(j<8?value[j+1]>>7:0u));
        assert(ft_free_text(packed,decoded)&&!strcmp(decoded,samples[n]));
        packed[9]=8;assert(!ft_free_text(packed,decoded));
    }
    uint8_t invalid[10]={255,255,255,255,255,255,255,255,254,0};char rejected[14];
    assert(!ft_free_text(invalid,rejected));
    uint8_t telem[10]={0};char hexout[19];
    setbit(telem,71,1);setbit(telem,73,1);
    assert(ft_telemetry(telem,hexout)&&!strcmp(hexout,"000000000000000000"));
    for(unsigned i=0;i<71;++i)setbit(telem,i,1);
    assert(ft_telemetry(telem,hexout)&&!strcmp(hexout,"7FFFFFFFFFFFFFFFFF"));
    for(unsigned i=0;i<71;++i)setbit(telem,i,i%2);
    assert(ft_telemetry(telem,hexout));
    assert(!strcmp(hexout,"2AAAAAAAAAAAAAAAAA"));
    setbit(telem,76,1);assert(!ft_telemetry(telem,hexout));
    char grid[5];
    for(unsigned a=0;a<18;++a)for(unsigned b=0;b<18;++b)
        for(unsigned x=0;x<10;++x)for(unsigned y=0;y<10;++y){
            unsigned value=((a*18u+b)*10u+x)*10u+y;
            assert(ft_grid4(value,grid));
            assert(grid[0]==(char)('A'+a)&&grid[1]==(char)('A'+b)&&
                   grid[2]==(char)('0'+x)&&grid[3]==(char)('0'+y)&&!grid[4]);
        }
    assert(!ft_grid4(32400,grid)&&!ft_grid4(32767,grid));
    assert(!ft_grid4(0,0));
    const char *calls[]={"WG5EEK"," K1ABC"," W9XYZ","2E0XX "," N0A  "};
    const char *expected_calls[]={"WG5EEK","K1ABC","W9XYZ","2E0XX","N0A"};
    const char *a1=" 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    const char *a2="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    const char *a3=" ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    char callout[7];
    for(unsigned j=0;j<sizeof calls/sizeof calls[0];++j){
        const char *s=calls[j];
        assert(s[2]>='0'&&s[2]<='9');
        uint32_t v=(uint32_t)(strchr(a1,s[0])-a1);
        v=v*36u+(uint32_t)(strchr(a2,s[1])-a2);
        v=v*10u+(uint32_t)(s[2]-'0');
        for(unsigned k=3;k<6;++k)v=v*27u+(uint32_t)(strchr(a3,s[k])-a3);
        assert(ft_basecall(v+2063592u+4194304u,callout));
        assert(!strcmp(callout,expected_calls[j]));
    }
    assert(!ft_basecall(0,callout)&&!ft_basecall(2063592u,callout));
    /* All remaining 28-bit values are allocated to mixed-radix calls.
     * The final value is representable, even if not an assigned callsign. */
    assert(ft_basecall(0x0fffffffu,callout)&&!strcmp(callout,"ZZ9ZZZ"));
    assert(!ft_basecall(0x10000000u,callout));
    assert(!ft_basecall(UINT32_MAX,callout));
    assert(!ft_basecall(6257895u,callout));
    assert(ft_basecall(6257896u,callout)&&!strcmp(callout,"00"));
    char reportout[7];
    assert(ft_report15(0,false,reportout)&&!strcmp(reportout,"AA00"));
    assert(ft_report15(32399,true,reportout)&&!strcmp(reportout,"R RR99"));
    assert(!ft_report15(32400,false,reportout));
    assert(ft_report15(32401,false,reportout)&&!strcmp(reportout,""));
    assert(ft_report15(32402,false,reportout)&&!strcmp(reportout,"RRR"));
    assert(ft_report15(32403,false,reportout)&&!strcmp(reportout,"RR73"));
    assert(ft_report15(32404,false,reportout)&&!strcmp(reportout,"73"));
    assert(ft_report15(32405,false,reportout)&&!strcmp(reportout,"-30"));
    assert(ft_report15(32435,true,reportout)&&!strcmp(reportout,"R+00"));
    assert(ft_report15(32484,true,reportout)&&!strcmp(reportout,"R+49"));
    assert(!ft_report15(32485,false,reportout));
    assert(!ft_report15(32768,false,reportout));
    /* Construct a standard contact independently of the field reader. */
    uint32_t callcode=0;
    const char *cs="WG5EEK";
    callcode=(uint32_t)(strchr(a1,cs[0])-a1);
    callcode=callcode*36u+(uint32_t)(strchr(a2,cs[1])-a2);
    callcode=callcode*10u+(uint32_t)(cs[2]-'0');
    for(unsigned k=3;k<6;++k)callcode=callcode*27u+(uint32_t)(strchr(a3,cs[k])-a3);
    callcode+=6257896u;
    uint8_t contact[10]={0};char contactout[25];
    setbit(contact,26,1); /* CQ = 2 */
    for(unsigned i=0;i<28;++i)setbit(contact,29+i,(callcode>>(27-i))&1u);
    unsigned locator=((5u*18u+13u)*10u+2u)*10u;
    for(unsigned i=0;i<15;++i)setbit(contact,59+i,(locator>>(14-i))&1u);
    setbit(contact,76,1);
    assert(ft_contact77(contact,contactout)&&!strcmp(contactout,"CQ WG5EEK FN20"));
    setbit(contact,57,1);
    assert(ft_contact77(contact,contactout)&&!strcmp(contactout,"CQ WG5EEK/R FN20"));
    setbit(contact,76,0);setbit(contact,75,1);
    assert(ft_contact77(contact,contactout)&&!strcmp(contactout,"CQ WG5EEK/P FN20"));
    setbit(contact,28,1);
    assert(!ft_contact77(contact,contactout)&&!strcmp(contactout,"CQ WG5EEK/P FN20"));
    /* End-to-end corrected-word dispatch, including CRC and FT4 whitening. */
    setbit(contact,28,0);
    uint8_t word[12]={0};
    memcpy(word,contact,10);
    unsigned check=ft_crc77(word);
    for(unsigned i=0;i<14;++i)setbit(word,77+i,(check>>(13-i))&1u);
    assert(ft_decode91(word,false,contactout)==FT_MSG_CONTACT);
    assert(!strcmp(contactout,"CQ WG5EEK/P FN20"));
    word[0]^=128;
    assert(ft_decode91(word,false,contactout)==FT_MSG_INVALID);
    assert(!strcmp(contactout,"CQ WG5EEK/P FN20"));
    memset(word,0,sizeof word);
    assert(ft_decode91(word,false,contactout)==FT_MSG_TEXT);
    assert(!strcmp(contactout,"             "));
    memset(word,0,sizeof word);setbit(word,71,1);setbit(word,73,1);
    check=ft_crc77(word);
    for(unsigned i=0;i<14;++i)setbit(word,77+i,(check>>(13-i))&1u);
    assert(ft_decode91(word,false,contactout)==FT_MSG_TELEMETRY);
    assert(!strcmp(contactout,"000000000000000000"));
    const uint8_t mask[10]={0x4a,0x5e,0x89,0xb4,0xb0,0x8a,0x79,0x55,0xbe,0x28};
    memset(word,0,sizeof word);
    for(unsigned i=0;i<10;++i)word[i]=contact[i]^mask[i];
    check=ft_crc77(word);
    for(unsigned i=0;i<14;++i)setbit(word,77+i,(check>>(13-i))&1u);
    assert(ft_decode91(word,true,contactout)==FT_MSG_CONTACT);
    assert(!strcmp(contactout,"CQ WG5EEK/P FN20"));
    assert(ft_decode91(0,false,contactout)==FT_MSG_INVALID);
    const unsigned map[]={0,1,3,2,5,6,4,7};unsigned symbols=0;
    for(unsigned tones=4;tones<=8;tones*=2)for(unsigned k=0;k<tones;++k)for(unsigned sh=0;sh<8;++sh){uint32_t e[8]={0};int8_t q[3];e[map[k]]=20000;assert(ft_soft_bits(e,tones,sh,q));unsigned bits=tones==8?3:2;for(unsigned b=0;b<bits;++b)assert((q[b]>0)==!!(k&(1u<<(bits-b-1))));++symbols;}
    uint32_t e[8]={0};int8_t q[3];assert(ft_soft_bits(e,8,0,q)&&!q[0]&&!q[1]&&!q[2]);assert(!ft_soft_bits(e,2,0,q));e[7]=UINT32_MAX;assert(ft_soft_bits(e,8,0,q)&&q[0]==127&&q[1]==127&&q[2]==127);
    printf("CRC: %u valid/corrupted cases; soft demapping: %u symbol cases passed\n",cases,symbols);return 0;}
#endif
