/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Four completed preview rows in the published radio view. A producer writes
 * only in the radio task; the consumer sees a coherent copied view. The UI
 * owns the 120x90 preview, so view copies never contain a whole image. */
#include "sstv_preview.c"
enum { SM_ROWS=4 };
typedef struct { uint8_t y, pixel[SP_STRIDE]; } sm_row_t;
typedef struct { uint32_t generation; uint8_t seq; sm_row_t row[SM_ROWS]; } sm_mail_t;
typedef struct { sp_t preview; uint32_t generation; uint8_t seq; } sm_ui_t;
void sm_mail_reset(sm_mail_t *m)
{
    ++m->generation; m->seq=0;
}
/* Compatible with the Robot36 pixel callback. Each selected source row is
 * emitted synchronously from left to right in a single radio task call. */
void sm_mail_pixel(void *ctx,unsigned x,unsigned y,uint16_t c)
{
    sm_mail_t *m=ctx;
    if(!m || x>=240 || y>=240 || !(x&1u) || m->seq>=SP_H)return;
    unsigned oy=y*SP_H/240u;
    if(y!=(2u*oy+1u)*240u/(2u*SP_H))return;
    sm_row_t *r=&m->row[m->seq%SM_ROWS];
    unsigned ox=x/2u,shift=(ox&1u)*4u;
    uint8_t *p=&r->pixel[ox/2u];
    if(!shift)*p=0;
    *p=(uint8_t)((*p&~(15u<<shift))|(sp_quant(c)<<shift));
    if(ox==SP_W-1u){r->y=(uint8_t)oy;++m->seq;}
}
/* Late readers recover the most recent four rows; older missing rows remain
 * invalid. Start of a new generation clears the old image. */
void sm_mail_read(sm_ui_t *u,const sm_mail_t *m)
{
    if(u->generation!=m->generation){sp_reset(&u->preview);u->generation=m->generation;u->seq=0;}
    if(m->seq>SP_H || m->seq<u->seq)return;
    unsigned first=u->seq;
    if(m->seq-first>SM_ROWS)first=m->seq-SM_ROWS;
    for(unsigned i=first;i<m->seq;++i){
        const sm_row_t *r=&m->row[i%SM_ROWS];unsigned y=r->y;
        if(y>=SP_H)continue;
        __builtin_memcpy(u->preview.pixel[y],r->pixel,SP_STRIDE);
        unsigned mask=1u<<(y&7u);
        if(!(u->preview.valid[y/8u]&mask)){u->preview.valid[y/8u]|=(uint8_t)mask;++u->preview.count;}
    }
    u->seq=m->seq;
}
#ifdef SM_MAIL_SELFTEST
#include <assert.h>
#include <stdio.h>
static void send_row(sm_mail_t *m,unsigned y){unsigned sy=(2*y+1)*240/(2*SP_H);for(unsigned x=0;x<240;++x)sm_mail_pixel(m,x,sy,sp_color((x/2+y)%16));}
int main(void){sm_mail_t m={0};sm_ui_t u={0};uint8_t row[SP_STRIDE];sm_mail_reset(&m);
    for(unsigned y=0;y<SP_H;++y){send_row(&m,y);if(y%4==3||y==SP_H-1)sm_mail_read(&u,&m);}
    assert(u.preview.count==90);
    for(unsigned y=0;y<SP_H;++y){assert(sp_row(&u.preview,y,row));for(unsigned x=0;x<SP_W;++x)assert(((row[x/2]>>((x&1)*4))&15)==(x+y)%16);}
    sm_mail_reset(&m);for(unsigned y=0;y<10;++y)send_row(&m,y);sm_mail_read(&u,&m);assert(u.preview.count==4&&!sp_row(&u.preview,5,row)&&sp_row(&u.preview,6,row));
    sm_mail_read(&u,&m);assert(u.preview.count==4);sm_mail_reset(&m);sm_mail_read(&u,&m);assert(!u.preview.count);
    /* Missing source rows must stay invalid, not shift subsequent image
     * rows upward. A delayed UI may still recover the latest four rows. */
    sm_mail_reset(&m);
    send_row(&m,0);send_row(&m,2);send_row(&m,9);send_row(&m,40);
    sm_mail_read(&u,&m);
    assert(u.preview.count==4);
    assert(!sp_row(&u.preview,1,row)&&!sp_row(&u.preview,8,row));
    assert(sp_row(&u.preview,40,row));
    for(unsigned x=0;x<SP_W;++x)assert(((row[x/2]>>((x&1)*4))&15)==(x+40)%16);
    /* Reject impossible snapshot sequence without replacing valid pixels. */
    m.seq=SP_H+1;sm_mail_read(&u,&m);assert(u.preview.count==4&&u.seq==4);
    m.seq=3;sm_mail_read(&u,&m);assert(u.preview.count==4&&u.seq==4);
    sm_mail_reset(&m);send_row(&m,89);sm_mail_read(&u,&m);
    assert(u.preview.count==1&&sp_row(&u.preview,89,row)&&!sp_row(&u.preview,40,row));
    printf("SSTV mailbox: 90 rows, delayed reader, repeated read and reset passed; mailbox %zu B, UI %zu B\n",sizeof m,sizeof u);return 0;}
#endif
