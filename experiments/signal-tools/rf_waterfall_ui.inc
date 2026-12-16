/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Included by ui_menus.c, after monitor_save/monitor_leave. UI-task only.
 * A completed receiver-owned scan row is already copied into ui_view().
 * Never requests a tune or new RF ownership. */
#define RF_UI_ROWS 32u
static uint8_t rf_ui_history[RF_UI_ROWS][32];
static uint8_t rf_ui_next, rf_ui_count;
static uint32_t rf_ui_seq;
static bool rf_ui_seen;
static uint32_t rf_ui_first, rf_ui_step;
static uint8_t rf_ui_bins;
static bool rf_ui_full;
static bool rf_ui_cursor=true;
static bool rf_ui_center=true;
static void rf_ui_enter(void)
{
    rf_ui_next=rf_ui_count=0;
    rf_ui_seq=0;
    rf_ui_seen=false;
    rf_ui_first=rf_ui_step=0;rf_ui_bins=0;
}
static void rf_ui_append(const uint8_t *row)
{
    if(row)memcpy(rf_ui_history[rf_ui_next],row,32);
    else memset(rf_ui_history[rf_ui_next],0,32);
    rf_ui_next=(uint8_t)((rf_ui_next+1u)%RF_UI_ROWS);
    if(rf_ui_count<RF_UI_ROWS)++rf_ui_count;
}
static void rf_ui_collect(const radio_monitor_view_t *m)
{
    /* History cannot be reused across changes in scan geometry. */
    if(rf_ui_first!=m->spectrum_first || rf_ui_step!=m->spectrum_step ||
       rf_ui_bins!=m->spectrum_bins){
        rf_ui_enter();
        rf_ui_first=m->spectrum_first;rf_ui_step=m->spectrum_step;
        rf_ui_bins=m->spectrum_bins;
    }
    if(!m->spectrum_seq && !rf_ui_seen)return;
    if(rf_ui_seen && rf_ui_seq==m->spectrum_seq)return;
    if(rf_ui_seen){
        uint32_t gap=m->spectrum_seq-rf_ui_seq;
        /* A backwards sequence denotes a restarted scan, not missing rows.
         * For a forward gap retain the missing time slots, even when the
         * entire visible history has been lost. Unsigned wrap is supported. */
        if(gap>=UINT32_C(0x80000000)){rf_ui_next=rf_ui_count=0;}
        else {
            if(gap>=RF_UI_ROWS){
                rf_ui_next=rf_ui_count=0;
                gap=RF_UI_ROWS;
            }
            for(uint32_t i=1;i<gap;++i)rf_ui_append(NULL);
        }
    }
    rf_ui_append(m->spectrum_row);
    rf_ui_seen=true;rf_ui_seq=m->spectrum_seq;
}
static uint8_t rf_ui_level(unsigned age,unsigned bin)
{
    if(age>=rf_ui_count || bin>=64)return 0;
    unsigned row=(rf_ui_next+RF_UI_ROWS-1u-age)%RF_UI_ROWS;
    return (uint8_t)((rf_ui_history[row][bin/2u]>>((bin&1u)*4u))&15u);
}
static bool rf_ui_key(const input_event_t *ev)
{
    if(ev->gesture!=GESTURE_PRESS)return false;
    const radio_monitor_view_t *m=&ui_view()->monitor_scan;
    if(!monitor_active()||m->restore_fault)return false;
    if(ev->action==ACT_DIGIT_1){
        radio_req_monitor_scan(RADIO_MONITOR_SPECTRUM);
    }else if(ev->action==ACT_DIGIT_2){
        rf_ui_full=!rf_ui_full;
    }else if(ev->action==ACT_DIGIT_3){
        rf_ui_cursor=!rf_ui_cursor;
    }else if(ev->action==ACT_DIGIT_4){
        rf_ui_center=!rf_ui_center;
    }else if(ev->action==ACT_SELECT){
        monitor_select(MS_PAUSE,false);
    }else if(ev->action==ACT_NAV_UP){
        monitor_select(MS_SKIP,false);
    }else if(ev->action==ACT_NAV_DOWN && m->state==MC_HELD){
        monitor_save();
    }else return false;
    ui_dirty();return true;
}
static void rf_ui_draw(void)
{
    const radio_monitor_view_t *m=&ui_view()->monitor_scan;
    static const color_t palette[]={0,RGB565(0,0,80),RGB565(0,40,120),RGB565(0,100,150),
        RGB565(0,200,70),RGB565(220,230,0),RGB565(255,145,0),RGB565(255,35,0)};
    const font_t *f=ui_layout.tiny;
    char line[40];sbuf_t b;
    gfx_clear(ui_col.bg);
    int top=ui_draw_top(ui_view(),&ui_st,rf_ui_full?"Full waterfall":"RF waterfall",NULL)+2;
    int w=gfx_width(), bottom=ui_layout.hint_y-f->h-2;
    if(!monitor_active()||m->restore_fault||m->spectrum_bins<2||m->spectrum_bins>64){
        rf_ui_enter();
        gfx_text(f,2,top,m->restore_fault?"Restore failed. TX locked.":"No bounded sweep",ui_col.fg);
    }else{
        rf_ui_collect(m);
        sb_init(&b,line,sizeof line);sb_freq(&b,m->hz);
        sb_str(&b,m->state==MC_HELD?"  Held":m->state==MC_PAUSED?"  Paused":m->spectrum_continuous?"  Continuous":"  Sweeping");
        gfx_text(f,2,top,line,ui_col.fg);top+=f->h+2;
        int h=bottom-top;
        if(h>=32 && w>=64){
            int trace=rf_ui_full?0:h/3,base=top+trace-1;
            int water=rf_ui_full?top:top+trace+2,wh=bottom-water;
            int16_t edges[65];
            for(unsigned bin=0;bin<=m->spectrum_bins;++bin)
                edges[bin]=(int16_t)((int)bin*w/m->spectrum_bins);
            if(!rf_ui_full){
            gfx_hline(0,base,w,ui_col.line);
            for(unsigned bin=0;bin<m->spectrum_bins;++bin){
                int x0=edges[bin],x1=edges[bin+1u];
                unsigned level=rf_ui_level(0,bin);
                if(level){
                    int bh=(int)level*(trace-1)/15;
                    if(bh>0)gfx_fill(x0,base-bh,x1-x0,bh,ui_col.rx);
                }
            }
            }
            /* Coalesce adjacent bins of the same displayed color. The LCD
             * still receives a complete redraw, but fewer fill calls. */
            /* Decode each packed history row once. Avoid a modulo and
             * history bounds check for every individual display bin. */
            unsigned history_row=(rf_ui_next+RF_UI_ROWS-1u)%RF_UI_ROWS;
            for(unsigned age=0;age<rf_ui_count;++age){
                const uint8_t *packed=rf_ui_history[history_row];
                history_row=history_row?history_row-1u:RF_UI_ROWS-1u;
                int y0=water+(int)age*wh/RF_UI_ROWS,y1=water+(int)(age+1u)*wh/RF_UI_ROWS;
                if(y1<=y0)continue;
                unsigned start=0,prev=0;
                for(unsigned bin=0;bin<=m->spectrum_bins;++bin){
                    unsigned q=bin<m->spectrum_bins?(packed[bin>>1u]>>((bin&1u)*4u))&15u:0;
                    unsigned p=(q+1u)/2u;
                    if(p>7u)p=7u;
                    if(p==prev)continue;
                    if(prev){
                        int x0=edges[start],x1=edges[bin];
                        if(x1>x0)gfx_fill(x0,y0,x1-x0,y1-y0,palette[prev]);
                    }
                    start=bin;prev=p;
                }
            }
            /* Stable center reference independent of the moving scan cursor. */
            if(rf_ui_center)
                for(int y=top;y<bottom;y+=6)gfx_fill(w/2,y,1,1,ui_col.dim);
            /* Mark the current scan bin, not an interpolated or stale frequency.
             * Draw a dotted marker so the underlying history remains visible. */
            if(rf_ui_cursor && m->spectrum_step && m->hz>=m->spectrum_first){
                uint32_t delta=m->hz-m->spectrum_first;
                uint32_t bin=delta/m->spectrum_step;
                if(! (delta % m->spectrum_step) && bin<m->spectrum_bins){
                    int x0=(int)bin*w/m->spectrum_bins;
                    int x1=(int)(bin+1u)*w/m->spectrum_bins;
                    int x=x0+(x1-x0)/2;
                    for(int y=top;y<bottom;y+=4)gfx_fill(x,y,1,2<=bottom-y?2:1,ui_col.fg);
                }
            }
            if(!rf_ui_count)gfx_text(f,2,water,"Waiting for first sweep",ui_col.fg);
            sb_init(&b,line,sizeof line);sb_freq(&b,m->spectrum_first);sb_str(&b," - ");
            sb_freq(&b,m->spectrum_first+(m->spectrum_bins-1u)*m->spectrum_step);
            gfx_text(f,2,bottom,line,ui_col.dim);
        }
    }
    ui_draw_bottom(&ui_st,"1 sweep 2 view 3/4 marks");
    ui_draw_banner(&ui_st);
}
static const ui_scr_def_t rf_waterfall_screen={
    .name="rf-waterfall",.flags=SF_FIELD,.draw=rf_ui_draw,.key=rf_ui_key,.enter=rf_ui_enter,
};
