/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Included by ui_menus.c, after monitor_save/monitor_leave. UI-task only.
 * A completed receiver-owned scan row is already copied into ui_view().
 * Dedicated mode requests only RX-owned spectrum sweeps. */
#define RF_UI_ROWS 32u
static uint8_t rf_ui_history[RF_UI_ROWS][33];
static uint8_t rf_ui_next, rf_ui_count;
static uint32_t rf_ui_seq;
static bool rf_ui_seen;
static uint32_t rf_ui_first, rf_ui_step;
static uint8_t rf_ui_bins;
static bool rf_ui_full;
static bool rf_ui_cursor=false;
static bool rf_ui_center=true;
static void rf_ui_reset(void)
{
    rf_ui_next=rf_ui_count=0;
    rf_ui_seq=0;
    rf_ui_seen=false;
    rf_ui_first=rf_ui_step=0;rf_ui_bins=0;
}
// Five real spans. The 65-position raster includes the center itself,
// 32 bins on either side at the default 6.25 kHz spacing.
static const uint32_t rf_steps[]={6250,6250,6250,12500,25000};
static const uint8_t rf_half_bins[]={8,16,32,32,32};
static uint32_t rf_tuned_hz;
static uint8_t rf_zoom=2;
static bool rf_direct,rf_requested;
static bool rf_request_span(unsigned zoom)
{
    if(zoom>=5u)return false;
    const radio_monitor_view_t *m=&ui_view()->monitor_scan;
    if(monitor_active() && !m->spectrum_only)return false;
    uint32_t step=rf_steps[zoom],n=0;
    for(uint8_t i=0;i<board_band_count();++i){
        if(!monitor_supported_band(i))continue;
        const band_t *b=&board.bands[i];
        if(rf_tuned_hz<b->lo_hz || rf_tuned_hz>b->hi_hz)continue;
        uint32_t a=(rf_tuned_hz-b->lo_hz)/step,z=(b->hi_hz-rf_tuned_hz)/step;
        if(a>z)a=z;
        if(a>rf_half_bins[zoom])a=rf_half_bins[zoom];
        if(a>n)n=a;
    }
    if(!n || !board_in_band(rf_tuned_hz-n*step,false) ||
       !board_in_band(rf_tuned_hz+n*step,false))return false;
    if(!radio_req_monitor_spectrum(rf_tuned_hz-n*step,rf_tuned_hz+n*step,step))return false;
    rf_requested=true;
    rf_zoom=(uint8_t)zoom;rf_ui_reset();
    return true;
}
static void rf_ui_enter(void)
{
    rf_ui_reset();
    rf_direct=ui_frame()->arg==1u;
    rf_requested=false;
    if(rf_direct){
        rf_tuned_hz=ui_view()->ch.rx_hz;
        rf_zoom=2;rf_ui_center=true;rf_ui_cursor=false;rf_ui_full=false;
        if(!rf_request_span(rf_zoom))ui_toast("Sweep unavailable");
    }
}
static void rf_ui_leave(void)
{
    if(rf_direct && rf_requested && (ui_view()->monitor_scan.spectrum_only || !monitor_active()))
        radio_req_monitor_scan(RADIO_MONITOR_STOP);
    rf_requested=rf_direct=false;
}
static void rf_ui_append(const uint8_t *row)
{
    if(row)memcpy(rf_ui_history[rf_ui_next],row,33);
    else memset(rf_ui_history[rf_ui_next],0,33);
    rf_ui_next=(uint8_t)((rf_ui_next+1u)%RF_UI_ROWS);
    if(rf_ui_count<RF_UI_ROWS)++rf_ui_count;
}
static void rf_ui_collect(const radio_monitor_view_t *m)
{
    /* History cannot be reused across changes in scan geometry. */
    if(rf_ui_first!=m->spectrum_first || rf_ui_step!=m->spectrum_step ||
       rf_ui_bins!=m->spectrum_bins){
        rf_ui_reset();
        rf_ui_first=m->spectrum_first;rf_ui_step=m->spectrum_step;
        rf_ui_bins=m->spectrum_bins;
    }
    if(!m->spectrum_seq && !rf_ui_seen)return;
    if(rf_ui_seen && rf_ui_seq==m->spectrum_seq)return;
    // A UI snapshot can miss rows. Never display invented black stripes.
    if(rf_ui_seen && m->spectrum_seq-rf_ui_seq>=UINT32_C(0x80000000))
        rf_ui_next=rf_ui_count=0;
    rf_ui_append(m->spectrum_row);
    rf_ui_seen=true;rf_ui_seq=m->spectrum_seq;
}
static uint8_t rf_ui_level(unsigned age,unsigned bin)
{
    if(age>=rf_ui_count || bin>=65)return 0;
    unsigned row=(rf_ui_next+RF_UI_ROWS-1u-age)%RF_UI_ROWS;
    return (uint8_t)((rf_ui_history[row][bin/2u]>>((bin&1u)*4u))&15u);
}
static bool rf_ui_key(const input_event_t *ev)
{
    if(ev->gesture!=GESTURE_PRESS)return false;
    const radio_monitor_view_t *m=&ui_view()->monitor_scan;
    if(rf_direct){
        if(ev->action>=ACT_DIGIT_1 && ev->action<=ACT_DIGIT_5){
            if(!rf_request_span(ev->action-ACT_DIGIT_1))ui_toast("Sweep unavailable");
        }else if(ev->action==ACT_NAV_UP || ev->action==ACT_NAV_DOWN){
            int z=(int)rf_zoom+(ev->action==ACT_NAV_UP?1:-1);
            if(z>=0 && z<5 && !rf_request_span((unsigned)z))ui_toast("Sweep unavailable");
        }else if(ev->action==ACT_DIGIT_6)rf_ui_full=!rf_ui_full;
        else if(ev->action==ACT_DIGIT_7)rf_ui_cursor=!rf_ui_cursor;
        else if(ev->action==ACT_SELECT){
            if(m->spectrum_only && monitor_active() && !m->restore_fault)
                monitor_select(MS_PAUSE,false);
            else if(!rf_request_span(rf_zoom))ui_toast("Sweep unavailable");
        }else return false;
        ui_dirty();return true;
    }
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
    static const color_t palette[]={0,RGB565(0,0,24),RGB565(0,0,64),RGB565(0,38,145),
        RGB565(0,145,170),RGB565(35,205,60),RGB565(255,200,0),RGB565(255,35,0)};
    const font_t *f=ui_layout.tiny;
    char line[40];sbuf_t b;
    gfx_clear(ui_col.bg);
    gfx_reserve_colors(palette,8); // preserve heat colors on 16-color LCD
    int top=ui_draw_top(ui_view(),&ui_st,rf_ui_full?"Full waterfall":"RF waterfall",NULL)+2;
    int w=gfx_width(), bottom=ui_layout.hint_y-f->h-2;
    if(!monitor_active()||m->restore_fault||m->spectrum_bins<2||m->spectrum_bins>65){
        rf_ui_reset();
        gfx_text(f,2,top,m->restore_fault?"Restore failed. TX locked.":
            rf_direct?"OK start / select span":"No bounded sweep",ui_col.fg);
    }else{
        rf_ui_collect(m);
        unsigned peak=m->spectrum_peak_bin;
        bool have_peak=rf_ui_count && m->spectrum_peak_dbm<0 && peak<m->spectrum_bins;
        uint32_t center=m->spectrum_first+(m->spectrum_bins-1u)*m->spectrum_step/2u;
        sb_init(&b,line,sizeof line);sb_freq(&b,center);
        sb_str(&b,"  ");
        uint32_t span=(m->spectrum_bins-1u)*m->spectrum_step;
        sb_u32(&b,span/1000u,1);
        if(span%1000u){sb_chr(&b,'.');sb_u32(&b,(span%1000u)/100u,1);}
        sb_str(&b,"k");
        gfx_text(f,2,top,line,ui_col.fg);top+=f->h+1;
        sb_init(&b,line,sizeof line);
        if(have_peak) {sb_str(&b,"Pk ");sb_freq(&b,m->spectrum_first+peak*m->spectrum_step);sb_chr(&b,' ');sb_i32(&b,m->spectrum_peak_dbm);sb_str(&b,"dBm");}
        else sb_str(&b,"No peak above floor");
        gfx_text(f,2,top,line,ui_col.fg);top+=f->h+1;
        int h=bottom-top;
        if(h>=32 && w>=64){
            int trace=rf_ui_full?0:h/3,base=top+trace-1;
            int water=rf_ui_full?top:top+trace+2,wh=bottom-water;
            gfx_fill(0,top,w,h,0);
            int16_t edges[66];
            for(unsigned bin=0;bin<=m->spectrum_bins;++bin)
                edges[bin]=(int16_t)((int)bin*w/m->spectrum_bins);
            if(!rf_ui_full){
            gfx_hline(0,base,w,ui_col.line);
            int last_y=base;
            for(unsigned bin=0;bin<m->spectrum_bins;++bin){
                int x0=edges[bin],x1=edges[bin+1u];
                unsigned level=rf_ui_level(0,bin);
                int y=base-(int)level*(trace-1)/15;
                unsigned q=(level+1u)/2u;if(q>7u)q=7u;
                color_t c=q?palette[q]:ui_col.line;
                // Step trace represents measured bin widths; no invented
                // frequencies, interpolated peaks or giant filled columns.
                gfx_hline(x0,y,x1-x0,c);
                if(bin && y!=last_y)gfx_vline(x0,y<last_y?y:last_y,
                    (y<last_y?last_y-y:y-last_y)+1,c);
                last_y=y;
            }
            }
            if(!rf_ui_full && have_peak){
                int x=edges[peak]+(edges[peak+1u]-edges[peak])/2;
                gfx_fill(x-1,top,3,2,RGB565(255,220,0));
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
            sb_init(&b,line,sizeof line);sb_freq(&b,m->spectrum_first);
            gfx_text(f,1,bottom,line,ui_col.dim);
            sb_init(&b,line,sizeof line);
            sb_freq(&b,m->spectrum_first+(m->spectrum_bins-1u)*m->spectrum_step);
            gfx_text(f,w-gfx_text_width(f,line)-1,bottom,line,ui_col.dim);
        }
    }
    ui_draw_bottom(&ui_st,rf_direct?"1-5 span  OK pause":"1 sweep 2 view 3/4 marks");
    ui_draw_banner(&ui_st);
}
static const ui_scr_def_t rf_waterfall_screen={
    .name="rf-waterfall",.flags=SF_FIELD,.draw=rf_ui_draw,.key=rf_ui_key,.enter=rf_ui_enter,.leave=rf_ui_leave,
};
