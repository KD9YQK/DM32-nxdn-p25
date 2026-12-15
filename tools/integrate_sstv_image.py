#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Connect Robot36 PCM and compact preview to the existing data receive tool."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]

def integrate_sstv_image(tree, files):
    def edit(rel, old, new):
        p = tree/rel
        src = files[p] if p in files else p.read_text()
        if src.count(old) != 1:
            raise RuntimeError('SSTV image anchor missing/ambiguous: '+old)
        files[p] = src.replace(old,new)

    # Generate private, namespaced implementations from the tested components.
    # Types only go into shared headers. No full image in any radio-view copy.
    words = ('sf_t sf_reset sf_feed R36_W R36_H R36_C R36_N r36_t r36_pixel_t '
             'intensity clamp rgb near r36_line ss36_t ss36_reset ss36_frequency ss36_feed '
             'SP_W SP_H SP_STRIDE sp_t sp_palette sp_color sp_quant sp_reset sp_pixel sp_row '
             'SM_ROWS sm_row_t sm_mail_t sm_ui_t sm_mail_reset sm_mail_pixel sm_mail_read').split()
    word_rx = re.compile(r'\b(?:'+'|'.join(words)+r')\b')
    type_rx = re.compile(r'^(?:enum \{[^}]+\};|typedef struct \{[^}]+\}\s+\w+;|typedef void \(\*\w+\)[^;]+;)',re.M)
    types = []
    impls = {}
    for name, macro in (('sstv_freq','SF_SELFTEST'),('sstv_robot36','R36_SELFTEST'),
                        ('sstv_stream','SS36_SELFTEST'),('sstv_preview','SP_SELFTEST'),
                        ('sstv_mailbox','SM_MAIL_SELFTEST')):
        src=(ROOT/'experiments/signal-tools'/f'{name}.c').read_text().split('#ifdef '+macro)[0]
        src=word_rx.sub(lambda m:'pc_'+m.group(),src)
        src='\n'.join(line for line in src.splitlines() if not line.startswith('#include "'))
        types.extend(m.group() for m in type_rx.finditer(src))
        src=type_rx.sub('',src)
        src=re.sub(r'^(void|bool|int|uint16_t) (pc_\w+)\(',r'static __attribute__((unused)) \1 \2(',src,flags=re.M)
        impls[name]=src
    files[tree/'core/radio/pc_sstv_types.h']=(
        '#ifndef PC_SSTV_TYPES_H\n#define PC_SSTV_TYPES_H\n#include <stdint.h>\n#include <stdbool.h>\n'
        +'\n'.join(types)+'\n#endif\n')
    header='#include "radio/pc_sstv_types.h"\n'
    files[tree/'core/radio/pc_sstv_radio.inc']=header+'\n'.join(impls.values())
    files[tree/'core/ui/pc_sstv_ui.inc']=header+'\n'.join(impls[k] for k in ('sstv_preview','sstv_mailbox'))

    p=tree/'core/radio/radio.h'
    files[p]=header+(files[p] if p in files else p.read_text())
    edit('core/radio/radio.h','uint8_t data_rx; /* 0 Morse, 1 DTMF, 2 RTTY, 3 PSK31, 4 SSTV VIS */',
         'uint8_t data_rx; /* 0 Morse, 1 DTMF, 2 RTTY, 3 PSK31, 4 SSTV */\n'
         '\t\tpc_sm_mail_t sstv_rows;\n\t\tbool sstv_receiving;')
    edit('core/radio/radio_sm.h','pc_data_rx_t data_detector;',
         'union { pc_data_rx_t data_detector; pc_ss36_t sstv_stream; };\n\tbool sstv_armed;')
    p='core/radio/radio_sm.c'
    edit(p,'#include "radio/pc_dtmf_impl.inc"',
         '#include "radio/pc_dtmf_impl.inc"\n#include "radio/pc_sstv_radio.inc"')
    edit(p,'sm->view.cw.data_rx = 0;',
         'sm->view.cw.data_rx = 0;\n\tsm->sstv_armed = false;\n\tsm->view.cw.sstv_receiving = false;')
    edit(p,'memset(&sm->data_detector, 0, sizeof sm->data_detector);',
         'memset(&sm->data_detector, 0, sizeof sm->data_detector);\n'
         '\tsm->sstv_armed = false;\n\tsm->view.cw.sstv_receiving = false;\n'
         '\tif (sm->view.cw.data_rx == 4) pc_sm_mail_reset(&sm->view.cw.sstv_rows);')
    edit(p,'int vis = pc_rx_sstv_vis_feed(&sm->data_detector.vis, samples[i]);',
         'if (sm->sstv_armed) {\n'
         '\t\t\t\t\t\tuint8_t seq = sm->view.cw.sstv_rows.seq;\n'
         '\t\t\t\t\t\tpc_ss36_feed(&sm->sstv_stream, samples[i], pc_sm_mail_pixel, &sm->view.cw.sstv_rows);\n'
         '\t\t\t\t\t\tif (seq != sm->view.cw.sstv_rows.seq) changed(sm);\n'
         '\t\t\t\t\t\tif (sm->sstv_stream.finished || (!sm->sstv_stream.synced && sm->sstv_stream.tick > 16000u)) {\n'
         '\t\t\t\t\t\t\tsm->sstv_armed = false;\n\t\t\t\t\t\t\tsm->view.cw.sstv_receiving = false;\n'
         '\t\t\t\t\t\t\tmemset(&sm->data_detector.vis, 0, sizeof sm->data_detector.vis);\n'
         '\t\t\t\t\t\t\tchanged(sm);\n\t\t\t\t\t\t}\n'
         '\t\t\t\t\t\tbreak;\n\t\t\t\t\t}\n'
         '\t\t\t\t\tint vis = pc_rx_sstv_vis_feed(&sm->data_detector.vis, samples[i]);\n'
         '\t\t\t\t\tif (vis == 8) {\n'
         '\t\t\t\t\t\tpc_ss36_reset(&sm->sstv_stream);\n'
         '\t\t\t\t\t\tpc_sm_mail_reset(&sm->view.cw.sstv_rows);\n'
         '\t\t\t\t\t\tsm->sstv_armed = true;\n\t\t\t\t\t\tsm->view.cw.sstv_receiving = true;\n'
         '\t\t\t\t\t\tchanged(sm);\n\t\t\t\t\t}')
    p='core/ui/ui_menus.c'
    edit(p,'PC_DATA_SCREEN(vis_rx, 4, CW_RX_VIS_START, "SSTV VIS receive", "Mode header only")',
         '''#include "pc_sstv_ui.inc"
static pc_sm_ui_t pc_sstv_ui;
static void vis_rx_enter(void)
{
    radio_req_cw(CW_RX_VIS_START, 0, 0);
}
static bool vis_rx_key(const input_event_t *ev)
{
    return data_rx_key(ev, 4, CW_RX_VIS_START);
}
static void vis_rx_draw(void)
{
    const radio_view_t *v = ui_view();
    pc_sm_mail_read(&pc_sstv_ui, &v->cw.sstv_rows);
    gfx_clear(ui_col.bg);
    int top = ui_draw_top(v, &ui_st, "SSTV Robot36", NULL) + 2;
    const font_t *f = ui_layout.tiny;
    gfx_text(f, 2, top, v->cw.refused ? "FM capture unavailable" :
        v->cw.sstv_receiving ? "Receiving Robot36" :
        v->cw.active && v->cw.data_rx == 4 ? "Waiting for VIS 8" : "Stopped", ui_col.fg);
    top += f->h + 2;
    if (v->cw.data_rx == 4) {
        gfx_text(f, 2, top, v->cw.text, ui_col.dim);
        top += f->h + 2;
    }
    int w = gfx_width(), h = ui_layout.hint_y - top - 2;
    if (h > 0 && w > 0) {
        int pw = w, ph = w * 3 / 4;
        if (ph > h) { ph = h; pw = h * 4 / 3; }
        int left = (w - pw) / 2;
        uint8_t row[pc_SP_STRIDE];
        for (unsigned y = 0; y < pc_SP_H; ++y) {
            if (!pc_sp_row(&pc_sstv_ui.preview, y, row)) continue;
            int y0 = top + (int)y*ph/pc_SP_H, y1 = top + (int)(y+1u)*ph/pc_SP_H;
            if (y1 <= y0) continue;
            /* Merge identical palette colors into horizontal runs, without
             * another image buffer or any change to the preview raster. */
            unsigned start = 0;
            unsigned prev = row[0] & 15u;
            for (unsigned x = 1; x <= pc_SP_W; ++x) {
                unsigned next = x < pc_SP_W ?
                    (row[x/2u] >> ((x&1u)*4u)) & 15u : 16u;
                if (next == prev) continue;
                int x0 = left+(int)start*pw/pc_SP_W;
                int x1 = left+(int)x*pw/pc_SP_W;
                if (x1>x0) gfx_fill(x0,y0,x1-x0,y1-y0,pc_sp_color(prev));
                start = x;
                prev = next;
            }
        }
    }
    ui_draw_bottom(&ui_st, "OK start/stop  Back");
    ui_draw_banner(&ui_st);
}
static const ui_scr_def_t vis_rx_screen = {
    .name = "vis_rx", .flags = SF_FIELD, .draw = vis_rx_draw,
    .key = vis_rx_key, .enter = vis_rx_enter, .leave = data_rx_stop,
};''')
    edit(p,'"SSTV VIS receive"};', '"SSTV Robot36"};')
    print('Modem-free: Robot36 PCM receiver and compact LCD preview integrated')
