#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""RTTY TX, PSK31/63/125 TX, and CW TX with both T9 (SCR_TEXT) and an optional
onscreen keyboard (SCR_DATA_KB) featuring dedicated SPC, DEL, CLR, and SEND buttons."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def _edit(tree, rel, old, new):
    p = tree / rel
    src = p.read_text()
    c = src.count(old)
    if c != 1:
        raise RuntimeError(f"data_tx anchor mismatch ({c}) in {rel}: {old[:120]!r}")
    p.write_text(src.replace(old, new, 1))


def _build_pc_data_tx_inc():
    rtty_src = (ROOT / "experiments/signal-tools/rtty_tx.c").read_text().split("#ifdef RTTY_TX_SELFTEST")[0]
    rtty_src = re.sub(r'^#include ".*"\n', "", rtty_src, flags=re.M)
    rtty_src = re.sub(r"\brtty_tx_(\w+)\b", r"pc_rtty_tx_\1", rtty_src)
    rtty_src = re.sub(r"^uint16_t pc_rtty_tx_encode\(", "static uint16_t pc_rtty_tx_encode(", rtty_src, flags=re.M)

    psk_src = (ROOT / "experiments/signal-tools/psk_tx.c").read_text().split("#ifdef PSK_TX_SELFTEST")[0]
    psk_src = re.sub(r'^#include ".*"\n', "", psk_src, flags=re.M)
    psk_src = re.sub(r"\bpsk_tx_(\w+)\b", r"pc_psk_tx_\1", psk_src)
    psk_src = re.sub(r"^uint16_t pc_psk_tx_encode\(", "static uint16_t pc_psk_tx_encode(", psk_src, flags=re.M)
    vc_match = re.search(r"static const uint16_t vc\[128\]=\{[^}]+\};", (ROOT / "experiments/signal-tools/psk31_rx.c").read_text())
    vc_tbl = vc_match.group().replace("static const uint16_t vc[128]", "static const uint16_t pc_psk_tx_vc[128]")

    header = """/* Generated from experiments/signal-tools/{rtty_tx,psk_tx}.c */
#include <stdint.h>
#include <stddef.h>
"""
    return header + "\n/* --- RTTY ITA2 TX encoder --- */\n" + rtty_src + "\n/* --- BPSK Varicode TX encoder --- */\n" + vc_tbl + "\n" + psk_src


def _patch_hrc_afsk(tree):
    rel = "platform/hrc7000/hrc_afsk.c"
    old_state = """static uint16_t space_hz;\t// the space tone of this transmission: Bell 202's, or MDC-1200's
static volatile bool busy;"""
    new_state = """static uint16_t mark_hz;\t// the mark tone (Bell 202 / MDC-1200: 1200 Hz; RTTY/PSK: preset)
static uint16_t space_hz;\t// the space tone of this transmission (mark == space => BPSK)
static uint32_t tx_baud_x100;\t// baud * 100 (e.g. 4545, 5000, 10000, 3125, 6250, 12500)
static uint32_t tx_sample;\t// sample counter for RTTY/PSK modulation
static uint32_t tx_phase;\t// NCO phase (2^32 = 1 turn)
static uint32_t tx_last_bit;\t// previous symbol index for BPSK differential flip
static bool tx_psk;\t\t// true for BPSK31/63/125, false for FSK
static bool tx_psk_flip;\t// true when current symbol flipped phase by 180 deg
static volatile bool busy;

// 64-entry quarter-wave sine table (Q15, 0..pi/2) for RTTY/PSK TX (zero float)
static const int16_t tx_qsin[65] = {
\t0, 804, 1608, 2410, 3212, 4011, 4808, 5602, 6393, 7179, 7962, 8739, 9512, 10278, 11039, 11793,
\t12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530, 18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
\t23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790, 27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
\t30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
\t32767
};

static int16_t tx_sin_u32(uint32_t ph)
{
\tuint32_t idx = ph >> 24;
\tuint32_t q = idx >> 6;
\tuint32_t i = idx & 63u;
\tswitch (q & 3u) {
\tcase 0: return tx_qsin[i];
\tcase 1: return tx_qsin[64u - i];
\tcase 2: return (int16_t)(-tx_qsin[i]);
\tdefault: return (int16_t)(-tx_qsin[64u - i]);
\t}
}

static size_t tx_mod_data(int16_t *out, size_t max)
{
\tuint32_t inc_m = (uint32_t)(((uint64_t)mark_hz << 32) / 8000u);
\tuint32_t inc_s = (uint32_t)(((uint64_t)space_hz << 32) / 8000u);
\tsize_t n = 0;
\twhile (n < max) {
\t\tuint64_t num = (uint64_t)tx_sample * tx_baud_x100;
\t\tuint32_t bit = (uint32_t)(num / 800000u);
\t\tif (bit >= nbits)
\t\t\tbreak;
\t\tuint32_t bval = (tones[bit >> 3] >> (bit & 7u)) & 1u;
\t\tif (tx_psk) {
\t\t\tif (bit != tx_last_bit) {
\t\t\t\ttx_last_bit = bit;
\t\t\t\ttx_psk_flip = (bval == 0u);
\t\t\t\tif (tx_psk_flip)
\t\t\t\t\ttx_phase += 0x80000000u;
\t\t\t}
\t\t\tint32_t env = 32767;
\t\t\tif (tx_psk_flip) {
\t\t\t\t/* Linear envelope for a phase-changing symbol. */
\t\t\t\tuint32_t frac = (uint32_t)((num % 800000u) * 256u / 800000u);
\t\t\t\tint32_t d = (int32_t)frac - 128;
\t\t\t\tif (d < 0) d = -d;
\t\t\t\tenv = (d * 32767) / 128;
\t\t\t}
\t\t\tint32_t s = ((int32_t)tx_sin_u32(tx_phase) * env) / 32767;
\t\t\tout[n++] = (int16_t)((s * amp) / 32767);
\t\t\ttx_phase += inc_m;
\t\t} else {
\t\t\tout[n++] = (int16_t)(((int32_t)amp * tx_sin_u32(tx_phase)) / 32767);
\t\t\ttx_phase += bval ? inc_m : inc_s;
\t\t}
\t\ttx_sample++;
\t}
\treturn n;
}"""
    _edit(tree, rel, old_state, new_state)

    _edit(
        tree,
        rel,
        "size_t n = afsk_mod_fsk(&mod, tones, nbits, amp, AFSK_MARK_HZ, space_hz, chunk, C7_PROMPT_CHUNK);",
        "size_t n = (tx_baud_x100 == 120000u)\n"
        "\t\t\t\t\t? afsk_mod_fsk(&mod, tones, nbits, amp, mark_hz, space_hz, chunk, C7_PROMPT_CHUNK)\n"
        "\t\t\t\t\t: tx_mod_data(chunk, C7_PROMPT_CHUNK);",
    )

    old_check = """\t// 1200 baud with the mark at 1200 Hz: Bell 202 (space 2200 Hz), or MDC-1200 (space 1800 Hz, core/mdc)
\tif (modem == NULL || busy || n == 0 || baud != AFSK_BAUD || mark != AFSK_MARK_HZ ||
\t    (space != AFSK_SPACE_HZ && space != 1800u)) {
\t\treturn false;
\t}"""
    new_check = """\t// Allowed: APRS/MDC-1200 (1200 baud), RTTY FSK (45/50/100 baud), BPSK (31/63/125 baud, mark==space)
\tbool ok_aprs = (baud == AFSK_BAUD && mark == AFSK_MARK_HZ && (space == AFSK_SPACE_HZ || space == 1800u));
\tbool ok_rtty = ((baud == 45u || baud == 50u || baud == 100u) &&
\t\t\tmark >= 300u && mark <= 3000u && space >= 300u && space <= 3000u && mark != space);
\tbool ok_psk  = ((baud == 31u || baud == 63u || baud == 125u) &&
\t\t\tmark == space && mark >= 300u && mark <= 3000u);
\tif (modem == NULL || t == NULL || busy || n == 0 || (!ok_aprs && !ok_rtty && !ok_psk)) {
\t\treturn false;
\t}"""
    _edit(tree, rel, old_check, new_check)

    old_assign = """\ttones = t;
\tnbits = n;
\tspace_hz = space;"""
    new_assign = """\ttones = t;
\tnbits = n;
\tmark_hz = mark;
\tspace_hz = space;
\ttx_psk = ok_psk;
\ttx_baud_x100 = baud == 45u ? 4545u : baud == 31u ? 3125u : baud == 63u ? 6250u : (uint32_t)baud * 100u;
\ttx_sample = 0;
\ttx_phase = 0;
\ttx_last_bit = 0xFFFFFFFFu;
\ttx_psk_flip = false;"""
    _edit(tree, rel, old_assign, new_assign)


def _patch_radio_sm(tree):
    (tree / "core/radio/pc_data_tx.inc").write_text(_build_pc_data_tx_inc())

    _edit(
        tree,
        "core/radio/radio_sm.h",
        "\tbool cw_rf_key;\n\tuint32_t cw_hz;",
        "\tbool cw_rf_key;\n\tuint8_t data_tx_mode;\n\tuint8_t data_tx_buf[128];\n\tuint32_t cw_hz;",
    )

    _edit(
        tree,
        "core/radio/radio_sm.c",
        '#include "radio/pc_sstv_radio.inc"',
        '#include "radio/pc_sstv_radio.inc"\n#include "radio/pc_data_tx.inc"',
    )

    _edit(
        tree,
        "core/radio/radio_sm.c",
        """\tif (sm->view.state == RS_TX) {
\t\t(void)board.radio->tx_tone_key(false);
\t\tfm_tx_end(sm, false, now_ms);
\t}
\tsm->view.cw.rf_tx = false;
\tsm->cw_rf_key = false;""",
        """\tif (sm->data_tx_mode != 0u) {
\t\tif (board.afsk != NULL && board.afsk->tx_stop != NULL)
\t\t\tboard.afsk->tx_stop();
\t\tif (sm->view.state == RS_TX)
\t\t\tfm_tx_end(sm, false, now_ms);
\t\tsm->data_tx_mode = 0u;
\t} else if (sm->view.state == RS_TX) {
\t\t(void)board.radio->tx_tone_key(false);
\t\tfm_tx_end(sm, false, now_ms);
\t}
\tsm->view.cw.rf_tx = false;
\tsm->cw_rf_key = false;""",
    )

    _edit(
        tree,
        "core/radio/radio_sm.c",
        """void radio_sm_cw_send_text(radio_sm_t *sm, const char *text, uint8_t len, uint32_t control, uint32_t now_ms)
{
\tif (sm->view.cw.rf_tx)
\t\treturn;
\tcw_tool_config(sm, control);
\tcw_rf_begin(sm, text, len, now_ms);
}""",
        """static void data_tx_begin(radio_sm_t *sm, const char *text, uint8_t len, uint8_t mode, uint8_t preset, uint32_t now_ms)
{
\tstatic const uint16_t rt_baud[5]  = { 45u,   45u,   45u,   50u,   100u };
\tstatic const uint16_t rt_mark[5]  = { 2125u, 1275u, 2295u, 2125u, 2125u };
\tstatic const uint16_t rt_space[5] = { 2295u, 1445u, 2125u, 2295u, 2295u };
\tstatic const uint16_t ps_baud[5]  = { 31u,   31u,   63u,   63u,   125u };
\tstatic const uint16_t ps_hz[5]    = { 1000u, 1500u, 1000u, 1500u, 1500u };
\tuint8_t reason = tx_check(sm);
\tsm->view.cw.tx_deny = reason;
\tif (!cw_tool_available(sm) || sm->view.cw.preview || sm->cw_audio_guard || sm->power_off_req ||
\t    voice_streaming() || beep_morse_busy() || permit_busy() ||
\t    board.afsk == NULL || board.afsk->tx_start == NULL || board.afsk->tx_busy == NULL ||
\t    board.afsk->tx_stop == NULL || text == NULL || len == 0u || len > MORSE_TEXT_MAX || reason != TXDENY_NONE) {
\t\tsm->view.cw.refused = true;
\t\tchanged(sm);
\t\treturn;
\t}
\tchar msg[MORSE_TEXT_MAX + 1u];
\tmemcpy(msg, text, len);
\tmsg[len] = '\\0';
\tuint16_t nbits = 0u, baud = 0u, mark = 0u, space = 0u;
\tpreset %= 5u;
\tif (mode == 1u) {
\t\tnbits = pc_rtty_tx_encode(msg, sm->data_tx_buf, (uint16_t)sizeof(sm->data_tx_buf));
\t\tbaud = rt_baud[preset]; mark = rt_mark[preset]; space = rt_space[preset];
\t} else {
\t\tnbits = pc_psk_tx_encode(msg, pc_psk_tx_vc, sm->data_tx_buf, (uint16_t)sizeof(sm->data_tx_buf));
\t\tbaud = ps_baud[preset]; mark = ps_hz[preset]; space = ps_hz[preset];
\t}
\tif (nbits == 0u) {
\t\tsm->view.cw.refused = true;
\t\tchanged(sm);
\t\treturn;
\t}
\tcw_receive_stop(sm);
\tsm->view.cw.key_armed = false;
\tactivity(sm, now_ms);
\tend_reception(sm, now_ms);
\tsm->view.state = RS_TX;
\tsm->view.tx_auto = true;
\tsm->view.last_tx_ms = now_ms != 0 ? now_ms : 1;
\tsm->view.tx_deny = TXDENY_NONE;
\tsm->view.tx_elapsed_ms = 0;
\tsm->view.tot_warning = false;
\tsm->tot_warned = false;
\tsm->tx_start_ms = now_ms;
\tsm->view.cw.rf_tx = true;
\tsm->data_tx_mode = mode;
\tsm->cw_rf_start_ms = now_ms;
\toutputs(sm);
\tconst channel_t *ch = &sm->view.ch;
\tconst subtone_t *access = sm->view.talkaround ? &ch->rx_tone : &ch->tx_tone;
\tif (!key_tx(sm, radio_tx_frequency(&sm->view), (radio_bw_t)ch->bw, sm->view.power, access) ||
\t    !board.afsk->tx_start(sm->data_tx_buf, nbits, baud, mark, space, 50u)) {
\t\tcw_rf_stop(sm, now_ms);
\t\tsm->view.cw.tx_deny = board_refusal();
\t\tsm->view.cw.refused = true;
\t\tchanged(sm);
\t\treturn;
\t}
\tsm->view.cw.refused = false;
\tchanged(sm);
}

void radio_sm_cw_send_text(radio_sm_t *sm, const char *text, uint8_t len, uint32_t control, uint32_t now_ms)
{
\tif (sm->view.cw.rf_tx)
\t\treturn;
\tuint16_t tag = (uint16_t)(control >> 16);
\tif (tag == 1u || tag == 2u) {
\t\tdata_tx_begin(sm, text, len, (uint8_t)tag, (uint8_t)(control >> 8), now_ms);
\t\treturn;
\t}
\tcw_tool_config(sm, control);
\tcw_rf_begin(sm, text, len, now_ms);
}""",
    )

    _edit(
        tree,
        "core/radio/radio_sm.c",
        """\t\tbool key = morse_poll(&sm->cw_rf, now_ms);
\t\tif (key != sm->cw_rf_key) {""",
        """\t\tif (sm->data_tx_mode != 0u) {
\t\t\tif (board.afsk == NULL || board.afsk->tx_busy == NULL || !board.afsk->tx_busy())
\t\t\t\tcw_rf_stop(sm, now_ms);
\t\t\treturn;
\t\t}
\t\tbool key = morse_poll(&sm->cw_rf, now_ms);
\t\tif (key != sm->cw_rf_key) {""",
    )

    # Only the audio FFT can share a stationary scan stop. AM eligibility
    # also includes VIS and DTMF and must not grant them access to the scan.
    radio = "core/radio/radio_sm.c"
    _edit(tree, radio, "cw_tool_available_for(const radio_sm_t *sm, bool am_probe)",
          "cw_tool_available_for(const radio_sm_t *sm, bool waterfall, bool am_probe)")
    _edit(tree, radio, "cw_tool_available_for(sm, false)", "cw_tool_available_for(sm, false, false)")
    _edit(tree, radio, "cw_tool_available_for(sm, ((uint8_t)control",
          "cw_tool_available_for(sm, (uint8_t)control == CW_RX_AUDIO_FFT_START,\n"
          "\t\t                          ((uint8_t)control")
    _edit(tree, radio, "cw_tool_available_for(sm, sm->cw_capture &&",
          "cw_tool_available_for(sm, sm->cw_capture && sm->view.cw.data_rx == 7u,\n"
          "\t                           sm->cw_capture &&")
    _edit(tree, radio, "\tif (sm->standby || sm->hotspot || BENCH_HELD(sm) || sm->ptt || sm->view.scan ||",
          "\tbool held = sm->view.scan_phase == SCAN_PH_HOLD || sm->view.scan_phase == SCAN_PH_PAUSED;\n"
          "\tif (sm->standby || sm->hotspot || BENCH_HELD(sm) || sm->ptt || (sm->view.scan && !(waterfall && held)) ||")
    _edit(
        tree,
        "core/radio/radio_sm.c",
        """\t\tcw_tool_stop(sm, now_ms);
\t\tif (req->type == RREQ_PTT && req->arg != 0)
\t\t\treturn;\t// the first press exits receive/practice only""",
        """\t\tbool was_audio_fft = (sm->view.cw.data_rx == 7u && sm->view.cw.active &&
\t\t\t\t      !sm->view.cw.preview && !sm->view.cw.key_armed && !sm->view.cw.rf_tx);
\t\tcw_tool_stop(sm, now_ms);
\t\tif (req->type == RREQ_PTT && req->arg != 0 && !was_audio_fft)
\t\t\treturn;\t// the first press exits receive/practice only (audio FFT yields straight to TX)""",
    )

    # Persistent Home waterfall setting using reserved bit 3 of settings_t.sound_flags
    _edit(
        tree,
        "core/settings/settings.h",
        "#define SETTINGS_TA_FORMAT_MASK 0x06u",
        "#define SETTINGS_TA_FORMAT_MASK 0x06u\n#define SETTINGS_HOME_WF\t\t0x08u\t// mini Home audio waterfall (0 = off)",
    )
    _edit(
        tree,
        "core/ui/ui_svc.h",
        "\tUI_SET_COUNT",
        "\tUI_SET_HOME_WF,\n\tUI_SET_COUNT",
    )
    _edit(
        tree,
        "core/ui/ui_svc_storage.c",
        """\tcase UI_SET_KNOB_WHEN_LOCKED:
\t\tsettings_read(&st);
\t\treturn (st.sound_flags & SETTINGS_KNOB_LOCK) == 0;\t// stored as the lock, shown as the knob working""",
        """\tcase UI_SET_KNOB_WHEN_LOCKED:
\t\tsettings_read(&st);
\t\treturn (st.sound_flags & SETTINGS_KNOB_LOCK) == 0;\t// stored as the lock, shown as the knob working
\tcase UI_SET_HOME_WF:
\t\tsettings_read(&st);
\t\treturn (st.sound_flags & SETTINGS_HOME_WF) != 0;""",
    )
    _edit(
        tree,
        "core/ui/ui_svc_storage.c",
        """\tcase UI_SET_KNOB_WHEN_LOCKED:
\t\tst = settings_begin();
\t\tst->sound_flags = (uint8_t)(value == 0 ? st->sound_flags | SETTINGS_KNOB_LOCK :
\t\t\t\t\t\t\tst->sound_flags & ~SETTINGS_KNOB_LOCK);
\t\tsettings_end(hal_millis());
\t\treturn true;""",
        """\tcase UI_SET_KNOB_WHEN_LOCKED:
\t\tst = settings_begin();
\t\tst->sound_flags = (uint8_t)(value == 0 ? st->sound_flags | SETTINGS_KNOB_LOCK :
\t\t\t\t\t\t\tst->sound_flags & ~SETTINGS_KNOB_LOCK);
\t\tsettings_end(hal_millis());
\t\treturn true;
\tcase UI_SET_HOME_WF:
\t\tst = settings_begin();
\t\tst->sound_flags = (uint8_t)(value != 0 ? st->sound_flags | SETTINGS_HOME_WF :
\t\t\t\t\t\t\tst->sound_flags & ~SETTINGS_HOME_WF);
\t\tsettings_end(hal_millis());
\t\treturn true;""",
    )


def _patch_ui(tree):
    _edit(
        tree,
        "core/ui/ui_nav.h",
        "SCR_DTMF_RX, SCR_RTTY_RX, SCR_PSK_RX, SCR_VIS_RX, SCR_AUDIO_FFT, SCR_PAGING_ALPHA, SCR_PAGING_NUMERIC,",
        "SCR_DTMF_RX, SCR_RTTY_RX, SCR_PSK_RX, SCR_VIS_RX, SCR_AUDIO_FFT, SCR_PAGING_ALPHA, SCR_PAGING_NUMERIC, SCR_DATA_KB, SCR_TG_DIAL,",
    )
    _edit(
        tree,
        "core/ui/ui_nav.h",
        "bool ui_morse_tx_confirm(uint8_t screen, uint16_t focus);",
        "bool ui_morse_tx_confirm(uint8_t screen, uint16_t focus);\n"
        "bool ui_home_wf_active(void);\n"
        "void ui_home_wf_toggle(void);\n"
        "void ui_home_wf_sync(bool on_home);\n"
        "void ui_home_wf_draw(void);",
    )

    kb_block = """
/* === Onscreen Keyboard + T9 TX for RTTY, PSK, and CW === */
static uint8_t data_tx_target; /* 0 = CW, 1 = RTTY, 2 = PSK */
static uint8_t kb_row, kb_col;
static const char *const kb_rows[4] = {
    "QWERTYUIOP",
    "ASDFGHJKL0",
    "ZXCVBNM123",
    "456789.,/?"
};
static const char *const kb_act[4] = { "SPC", "DEL", "CLR", "SEND" };

static void rtty_send_text(void)
{
    if (*data_tx_msg != '\\0' &&
        !radio_req_cw_send_text(data_tx_msg, (uint8_t)strlen(data_tx_msg), rtty_preset, 1u))
        ui_toast("RTTY TX failed");
}

static void psk_send_text(void)
{
    if (*data_tx_msg != '\\0' &&
        !radio_req_cw_send_text(data_tx_msg, (uint8_t)strlen(data_tx_msg), psk_preset, 2u))
        ui_toast("PSK TX failed");
}

static void data_tx_send_now(void)
{
    uint8_t n = (uint8_t)strlen(data_tx_msg);
    if (n == 0u) return;
    if (data_tx_target == 1u) {
        if (!radio_req_cw_send_text(data_tx_msg, n, rtty_preset, 1u))
            ui_toast("RTTY TX failed");
    } else if (data_tx_target == 2u) {
        if (!radio_req_cw_send_text(data_tx_msg, n, psk_preset, 2u))
            ui_toast("PSK TX failed");
    } else {
        if (!radio_req_cw_send_text(data_tx_msg, n, morse_speed, morse_pitch))
            ui_toast("CW TX failed");
    }
}

static void data_kb_open(uint8_t target)
{
    data_tx_target = target;
    kb_row = 0;
    kb_col = 0;
    ui_push(SCR_DATA_KB, 0);
}

static bool data_kb_send_focused(void)
{
    return kb_row == 4u && kb_col == 3u;
}

static void data_kb_enter(void) {}

static void data_kb_append(char c)
{
    size_t n = strlen(data_tx_msg);
    if (n < DATA_TX_MAX) {
        data_tx_msg[n] = c;
        data_tx_msg[n + 1u] = '\\0';
    }
}

static bool data_kb_key(const input_event_t *ev)
{
    if (ev->gesture != GESTURE_PRESS && ev->gesture != GESTURE_REPEAT)
        return false;
    if (ev->action == ACT_BACK) {
        ui_pop();
        return true;
    }
    if (ev->action == ACT_CONTEXT) {
        /* Switch straight to T9 keypad (says "Message" + "OK send") */
        ui_pop();
#if CONFIG_DMR_SMS || CONFIG_APRS_AFSK
        if (data_tx_target == 1u) {
            text_open(data_tx_msg, DATA_TX_MAX, SCR_MESSAGE_TEXT);
            text_done = rtty_send_text;
        } else if (data_tx_target == 2u) {
            text_open(data_tx_msg, DATA_TX_MAX, SCR_MESSAGE_TEXT);
            text_done = psk_send_text;
        } else {
            text_open(morse_message, CODEPLUG_NAME_LEN, SCR_MESSAGE_TEXT);
            text_done = morse_send_text;
        }
#elif CONFIG_CHANNEL_EDIT
        if (data_tx_target == 1u)
            ui_menu_text_open(data_tx_msg, DATA_TX_MAX, rtty_send_text);
        else if (data_tx_target == 2u)
            ui_menu_text_open(data_tx_msg, DATA_TX_MAX, psk_send_text);
        else
            ui_menu_text_open(morse_message, CODEPLUG_NAME_LEN, morse_send_text);
#endif
        return true;
    }
    uint8_t cols = kb_row == 4u ? 4u : 10u;
    if (ev->action == ACT_NAV_LEFT) {
        kb_col = (uint8_t)((kb_col + cols - 1u) % cols);
        ui_dirty();
        return true;
    }
    if (ev->action == ACT_NAV_RIGHT) {
        kb_col = (uint8_t)((kb_col + 1u) % cols);
        ui_dirty();
        return true;
    }
    if (ev->action == ACT_NAV_UP) {
        if (kb_row == 4u) { kb_row = 3u; kb_col = (uint8_t)(kb_col * 2u + 1u); }
        else if (kb_row == 0u) { kb_row = 4u; kb_col = (uint8_t)(kb_col < 3u ? 0u : kb_col < 6u ? 1u : kb_col < 8u ? 2u : 3u); }
        else kb_row--;
        ui_dirty();
        return true;
    }
    if (ev->action == ACT_NAV_DOWN) {
        if (kb_row == 3u) { kb_row = 4u; kb_col = (uint8_t)(kb_col < 3u ? 0u : kb_col < 6u ? 1u : kb_col < 8u ? 2u : 3u); }
        else if (kb_row == 4u) { kb_row = 0u; kb_col = (uint8_t)(kb_col * 2u + 1u); }
        else kb_row++;
        ui_dirty();
        return true;
    }
    if (ev->action == ACT_QUICK) {
        size_t n = strlen(data_tx_msg);
        if (n > 0u) data_tx_msg[n - 1u] = '\\0';
        ui_dirty();
        return true;
    }
    if (ev->action == ACT_SELECT) {
        if (kb_row < 4u) {
            data_kb_append(kb_rows[kb_row][kb_col]);
        } else if (kb_col == 0u) {
            data_kb_append(' ');
        } else if (kb_col == 1u) {
            size_t n = strlen(data_tx_msg);
            if (n > 0u) data_tx_msg[n - 1u] = '\\0';
        } else if (kb_col == 2u) {
            data_tx_msg[0] = '\\0';
        } else {
            data_tx_send_now();
            ui_pop();
        }
        ui_dirty();
        return true;
    }
    return false;
}

static void data_kb_draw(void)
{
    const radio_view_t *v = ui_view();
    int W = gfx_width();
    const font_t *f = ui_layout.small;
    const font_t *tf = ui_layout.tiny;
    gfx_clear(ui_col.bg);
    const char *title = data_tx_target == 1u ? "RTTY TX" : data_tx_target == 2u ? "PSK TX" : "CW TX";
    int y = ui_draw_top(v, &ui_st, title, NULL) + 2;

    /* Text box showing message so far + cursor */
    int bh = f->h + 6;
    gfx_fill(4, y, W - 8, bh, ui_col.bg);
    gfx_rect(4, y, W - 8, bh, ui_col.line);
    char disp[DATA_TX_MAX + 2u];
    size_t len = strlen(data_tx_msg);
    size_t max_chars = (size_t)((W - 20) / (f->h > 10 ? 8 : 6));
    if (max_chars > DATA_TX_MAX) max_chars = DATA_TX_MAX;
    size_t off = len >= max_chars ? len - max_chars + 1u : 0u;
    size_t k = 0;
    while (data_tx_msg[off + k] && k < max_chars) { disp[k] = data_tx_msg[off + k]; k++; }
    disp[k++] = '_';
    disp[k] = '\\0';
    gfx_text(f, 8, y + 3, disp, ui_col.fg);
    y += bh + 4;

    /* Keyboard rows */
    int avail_h = ui_layout.hint_y - y - 4;
    int rh = avail_h / 5;
    if (rh < tf->h + 6) rh = tf->h + 6;
    int kw = (W - 8) / 10;
    for (uint8_t r = 0; r < 4u; r++) {
        int ry = y + (int)r * rh;
        for (uint8_t c = 0; c < 10u; c++) {
            int rx = 4 + (int)c * kw;
            bool sel = (kb_row == r && kb_col == c);
            gfx_fill(rx + 1, ry + 1, kw - 2, rh - 2, sel ? ui_col.focus : ui_col.bg);
            gfx_rect(rx + 1, ry + 1, kw - 2, rh - 2, sel ? ui_col.fg : ui_col.line);
            char ch[2] = { kb_rows[r][c], '\\0' };
            int tw = gfx_text_width(f, ch);
            gfx_text(f, rx + (kw - tw) / 2, ry + (rh - f->h) / 2, ch, sel ? ui_col.bg : ui_col.fg);
        }
    }

    /* Row 4: dedicated SPC | DEL | CLR | SEND buttons */
    int ry = y + 4 * rh;
    int bw = (W - 8) / 4;
    for (uint8_t c = 0; c < 4u; c++) {
        int rx = 4 + (int)c * bw;
        bool sel = (kb_row == 4u && kb_col == c);
        bool is_send = (c == 3u);
        uint16_t bg = sel ? ui_col.focus : ui_col.bg;
        uint16_t brd = sel ? ui_col.fg : (is_send ? ui_col.rx : ui_col.line);
        uint16_t fg = sel ? ui_col.bg : (is_send ? ui_col.rx : ui_col.fg);
        gfx_fill(rx + 1, ry + 1, bw - 2, rh - 2, bg);
        gfx_rect(rx + 1, ry + 1, bw - 2, rh - 2, brd);
        int tw = gfx_text_width(f, kb_act[c]);
        gfx_text(f, rx + (bw - tw) / 2, ry + (rh - f->h) / 2, kb_act[c], fg);
    }

    ui_draw_bottom(&ui_st, "OK press  # T9  * del  Back exit");
    ui_draw_banner(&ui_st);
}

static const ui_scr_def_t data_kb_screen = {
    .name = "data-kb", .flags = SF_FIELD, .draw = data_kb_draw,
    .key = data_kb_key, .enter = data_kb_enter,
};
"""

    _edit(
        tree,
        "core/ui/ui_menus.c",
        "PC_DATA_SCREEN(psk_rx, 3, CW_RX_PSK_START, \"PSK receive\", \"BPSK31 1000Hz auto AFC\")",
        "PC_DATA_SCREEN(psk_rx, 3, CW_RX_PSK_START, \"PSK receive\", \"BPSK31 1000Hz auto AFC\")\n" + kb_block,
    )

    # Update ui_morse_tx_confirm to suppress key beep on SEND for RTTY/PSK/CW keyboard and T9
    _edit(
        tree,
        "core/ui/ui_menus.c",
        """bool ui_morse_tx_confirm(uint8_t screen, uint16_t focus)
{
#if CONFIG_CHANNEL_EDIT
\tif (screen == SCR_TEXT && text_done == morse_send_text)
\t\treturn true;
#endif
\treturn screen == SCR_MORSE && morse_edit == 0 && focus >= MORSE_SEND_CQ && focus <= MORSE_SEND_73;
}""",
        """#include "radio/morse.h"
#include "radio/scan.h"
#define DATA_TX_MAX MORSE_TEXT_MAX
static char data_tx_msg[DATA_TX_MAX + 1u];
static void data_kb_open(uint8_t target);
static void rtty_send_text(void);
static void psk_send_text(void);
static bool data_kb_send_focused(void);

bool ui_morse_tx_confirm(uint8_t screen, uint16_t focus)
{
\tif (screen == SCR_DATA_KB && data_kb_send_focused())
\t\treturn true;
\tif (screen == SCR_MESSAGE_TEXT && (text_done == morse_send_text || text_done == rtty_send_text || text_done == psk_send_text))
\t\treturn true;
#if CONFIG_CHANNEL_EDIT
\tif (screen == SCR_TEXT && (text_done == morse_send_text || text_done == rtty_send_text || text_done == psk_send_text))
\t\treturn true;
#endif
\treturn screen == SCR_MORSE && morse_edit == 0 && focus >= MORSE_SEND_CQ && focus <= MORSE_SEND_73;
}""",
    )

    # Wire * -> Onscreen Keyboard and # -> T9 keypad on RTTY and PSK screens
    _edit(
        tree,
        "core/ui/ui_menus.c",
        """    if(ev->gesture==GESTURE_PRESS && ev->action==ACT_BACK && data_rx_len){""",
        """    if(ev->gesture==GESTURE_PRESS && ev->action==ACT_QUICK && (mode==2 || mode==3)){
        data_kb_open(mode==2 ? 1u : 2u);
        return true;
    }
    if(ev->gesture==GESTURE_PRESS && ev->action==ACT_CONTEXT && (mode==2 || mode==3)){
#if CONFIG_DMR_SMS || CONFIG_APRS_AFSK
        text_open(data_tx_msg, DATA_TX_MAX, SCR_MESSAGE_TEXT);
        text_done = mode==2 ? rtty_send_text : psk_send_text;
#elif CONFIG_CHANNEL_EDIT
        ui_menu_text_open(data_tx_msg, DATA_TX_MAX, mode==2 ? rtty_send_text : psk_send_text);
#endif
        return true;
    }
    if(ev->gesture==GESTURE_PRESS && ev->action==ACT_BACK && data_rx_len){""",
    )

    # Update bottom hint on RTTY/PSK screens
    _edit(
        tree,
        "core/ui/ui_menus.c",
        '"OK Rx  </> mode  Up/Dn"',
        '"OK Rx  </> mode  * KB  # T9"',
    )

    # Allow * on SCR_MORSE (CW) to open the onscreen keyboard too!
    _edit(
        tree,
        "core/ui/ui_menus.c",
        """static bool morse_key(const input_event_t *ev)
{
\tif (morse_edit == 0)
\t\treturn false;""",
        """static bool morse_key(const input_event_t *ev)
{
\tif (morse_edit == 0) {
\t\tif (ev->gesture == GESTURE_PRESS && ev->action == ACT_QUICK) {
\t\t\tdata_kb_open(0u);
\t\t\treturn true;
\t\t}
\t\treturn false;
\t}""",
    )

    # Register SCR_DATA_KB and SCR_TG_DIAL in the screen table
    _edit(
        tree,
        "core/ui/ui_menus.c",
        "\t[SCR_PAGING_NUMERIC] = &paging_numeric_screen,",
        "\t[SCR_PAGING_NUMERIC] = &paging_numeric_screen,\n\t[SCR_DATA_KB] = &data_kb_screen,\n\t[SCR_TG_DIAL] = &tg_dial_screen,",
    )

    # AnyTone-style hold-0 Quick Talkgroup Dialer (DMR, P25, NXDN)
    tg_dial_block = """
static char tg_dial_buf[8];
static uint8_t tg_dial_len;

static void tg_dial_enter(void)
{
    tg_dial_len = 0;
    tg_dial_buf[0] = '\\0';
}

static bool tg_dial_key(const input_event_t *ev)
{
    if (ev->gesture != GESTURE_PRESS && ev->gesture != GESTURE_REPEAT)
        return false;
    if (ev->action >= ACT_DIGIT_0 && ev->action <= ACT_DIGIT_9) {
        if (tg_dial_len < 5u) {
            tg_dial_buf[tg_dial_len++] = (char)('0' + (ev->action - ACT_DIGIT_0));
            tg_dial_buf[tg_dial_len] = '\\0';
            ui_dirty();
        }
        return true;
    }
    if (ev->action == ACT_BACK || ev->action == ACT_QUICK || ev->action == ACT_NAV_LEFT) {
        if (tg_dial_len > 0u) {
            tg_dial_buf[--tg_dial_len] = '\\0';
            ui_dirty();
        } else {
            ui_pop();
        }
        return true;
    }
    if (ev->action == ACT_SELECT) {
        if (tg_dial_len > 0u) {
            uint32_t id = 0;
            for (uint8_t i = 0; i < tg_dial_len; i++)
                id = id * 10u + (uint32_t)(tg_dial_buf[i] - '0');
            if (ui_svc_air_target(id))
                ui_toast("TG set");
            else
                ui_toast("Invalid TG (1-65535)");
        }
        ui_pop();
        return true;
    }
    return false;
}

static void tg_dial_draw(void)
{
    const radio_view_t *v = ui_view();
    int W = gfx_width();
    const font_t *big = ui_layout.small;
    const font_t *sm = ui_layout.small;
    const char *title = v->ch.mode == RADIO_MODE_P25 ? "P25 TG Dial" :
                        v->ch.mode == RADIO_MODE_NXDN ? "NXDN TG Dial" : "TG Dial";
    gfx_clear(ui_col.bg);
    int y = ui_draw_top(v, &ui_st, title, NULL) + 12;
    gfx_text(sm, (W - gfx_text_width(sm, "Enter Talkgroup (1-65535)")) / 2, y,
             "Enter Talkgroup (1-65535)", ui_col.dim);
    y += sm->h + 12;
    int bh = big->h + 12;
    gfx_fill(20, y, W - 40, bh, ui_col.bg);
    gfx_rect(20, y, W - 40, bh, ui_col.focus);
    char disp[10];
    memcpy(disp, tg_dial_buf, tg_dial_len);
    disp[tg_dial_len] = '_';
    disp[tg_dial_len + 1u] = '\\0';
    gfx_text(big, (W - gfx_text_width(big, disp)) / 2, y + 6, disp, ui_col.fg);
    ui_draw_bottom(&ui_st, "0-9 type  * del  OK set  Back exit");
    ui_draw_banner(&ui_st);
}

static const ui_scr_def_t tg_dial_screen = {
    .name = "tg-dial", .flags = SF_FIELD, .draw = tg_dial_draw,
    .key = tg_dial_key, .enter = tg_dial_enter,
};
"""
    _edit(
        tree,
        "core/ui/ui_menus.c",
        "static const ui_scr_def_t data_kb_screen = {",
        tg_dial_block + "\nstatic const ui_scr_def_t data_kb_screen = {",
    )
    _edit(
        tree,
        "core/ui/ui_app.c",
        """\tif (ev->action == ACT_CONTEXT && ev->gesture == GESTURE_LONG) {""",
        """\tif (ev->action == ACT_DIGIT_0 && ev->gesture == GESTURE_LONG && stack[sp].scr == SCR_HOME && view->state != RS_TX) {
#if CONFIG_DMR
\t\tif (view->ch.mode == RADIO_MODE_DMR) {
\t\t\tui_open_dmr_dial("");
\t\t\treturn;
\t\t}
#endif
#if CONFIG_P25 || CONFIG_NXDN
\t\tif (view->ch.mode == RADIO_MODE_P25 || view->ch.mode == RADIO_MODE_NXDN) {
\t\t\tui_push(SCR_TG_DIAL, 0);
\t\t\treturn;
\t\t}
#endif
\t\tui_toast("TG dial: DMR/P25/NXDN only");
\t\treturn;
\t}
\tif (ev->action == ACT_CONTEXT && ev->gesture == GESTURE_LONG) {""",
    )

    # Rename RTTY/PSK screens & menu labels (they now do both RX and TX)
    _edit(
        tree,
        "core/ui/ui_menus.c",
        'PC_DATA_SCREEN(rtty_rx, 2, CW_RX_RTTY_START, "RTTY receive", "45.45b M2125/S2295 170Hz")',
        'PC_DATA_SCREEN(rtty_rx, 2, CW_RX_RTTY_START, "RTTY", "45.45b M2125/S2295 170Hz")',
    )
    _edit(
        tree,
        "core/ui/ui_menus.c",
        'PC_DATA_SCREEN(psk_rx, 3, CW_RX_PSK_START, "PSK receive", "BPSK31 1000Hz auto AFC")',
        'PC_DATA_SCREEN(psk_rx, 3, CW_RX_PSK_START, "PSK", "BPSK31 1000Hz auto AFC")',
    )
    _edit(
        tree,
        "core/ui/ui_menus.c",
        '{"DTMF receive", "RTTY receive", "PSK31 (experimental)", "SSTV receive"',
        '{"DTMF receive", "RTTY", "PSK", "SSTV receive"',
    )
    _edit(
        tree,
        "tests/host/uiSignalToolsTest.c",
        '{"RTTY receive", SCR_RTTY_RX}',
        '{"RTTY", SCR_RTTY_RX}',
    )
    _edit(
        tree,
        "tests/host/uiSignalToolsTest.c",
        '{"PSK31 (experimental)", SCR_PSK_RX}',
        '{"PSK", SCR_PSK_RX}',
    )
    _edit(
        tree,
        "tests/host/uiSignalToolsTest.c",
        '{"RTTY receive",2},{"PSK31 (experimental)",3}',
        '{"RTTY",2},{"PSK",3}',
    )

    # Remove POCSAG alpha/numeric from Signal Tools (others are working on it upstream)
    # and add a "Home waterfall: ON/OFF" toggle right next to Audio waterfall.
    _edit(
        tree,
        "core/ui/ui_menus.c",
        "return (CONFIG_MONITOR_SCAN ? 1u : 0u) + (CONFIG_CW ? 8u : 0u);",
        "return (CONFIG_MONITOR_SCAN ? 1u : 0u) + (CONFIG_CW ? 7u : 0u);",
    )
    _edit(
        tree,
        "core/ui/ui_menus.c",
        """\tif (i >= signal_tools_count() - 7u && i < signal_tools_count()) {
\t\tstatic const char *const labels[] = {"DTMF receive", "RTTY", "PSK", "SSTV receive", "Audio waterfall", "POCSAG alpha", "POCSAG numeric"};
\t\tstr_copy(it->label, sizeof it->label, labels[i - (signal_tools_count() - 7u)]);""",
        """\tif (i >= signal_tools_count() - 6u && i < signal_tools_count()) {
\t\tuint16_t k = i - (signal_tools_count() - 6u);
\t\tif (k == 5u) {
\t\t\tstr_copy(it->label, sizeof it->label, home_wf_on ? "Home waterfall: ON" : "Home waterfall: OFF");
\t\t\treturn;
\t\t}
\t\tstatic const char *const labels[] = {"DTMF receive", "RTTY", "PSK", "SSTV receive", "Audio waterfall"};
\t\tstr_copy(it->label, sizeof it->label, labels[k]);""",
    )
    _edit(
        tree,
        "core/ui/ui_menus.c",
        """\tif (i >= signal_tools_count() - 7u && i < signal_tools_count()) {
\t\tstatic const ui_scr_t screens[] = {SCR_DTMF_RX, SCR_RTTY_RX, SCR_PSK_RX, SCR_VIS_RX, SCR_AUDIO_FFT, SCR_PAGING_ALPHA, SCR_PAGING_NUMERIC};
\t\tui_push(screens[i - (signal_tools_count() - 7u)], 0);""",
        """\tif (i >= signal_tools_count() - 6u && i < signal_tools_count()) {
\t\tuint16_t k = i - (signal_tools_count() - 6u);
\t\tif (k == 5u) {
\t\t\tui_home_wf_toggle();
\t\t\treturn;
\t\t}
\t\tstatic const ui_scr_t screens[] = {SCR_DTMF_RX, SCR_RTTY_RX, SCR_PSK_RX, SCR_VIS_RX, SCR_AUDIO_FFT};
\t\tui_push(screens[k], 0);""",
    )
    _edit(
        tree,
        "tests/host/uiSignalToolsTest.c",
        """        {"Audio waterfall", SCR_AUDIO_FFT},
        {"POCSAG alpha", SCR_PAGING_ALPHA},
        {"POCSAG numeric", SCR_PAGING_NUMERIC},""",
        """        {"Audio waterfall", SCR_AUDIO_FFT},""",
    )
    _edit(
        tree,
        "tests/host/uiSignalToolsTest.c",
        '{"SSTV receive",4},{"Audio waterfall",7},{"POCSAG alpha",8},{"POCSAG numeric",9}',
        '{"SSTV receive",4},{"Audio waterfall",7}',
    )

    # Let * (ACT_QUICK) reach RTTY, PSK, CW, and the onscreen keyboard instead of opening Quick Menu
    _edit(
        tree,
        "core/ui/ui_app.c",
        """\tbool typing = stack[sp].scr == SCR_TEXT || stack[sp].scr == SCR_APRS_TO ||
\t\tstack[sp].scr == SCR_MESSAGE_TEXT;""",
        """\tbool typing = stack[sp].scr == SCR_TEXT || stack[sp].scr == SCR_APRS_TO ||
\t\tstack[sp].scr == SCR_MESSAGE_TEXT
#if CONFIG_CW
\t\t|| stack[sp].scr == SCR_DATA_KB
#endif
\t\t;""",
    )
    _edit(
        tree,
        "core/ui/ui_app.c",
        """#if CONFIG_CHANNEL_EDIT
\t\t\t!(stack[sp].scr == SCR_CHANNEL && ui_channel_wants_star()) &&\t// * types the row's key
#endif""",
        """#if CONFIG_CHANNEL_EDIT
\t\t\t!(stack[sp].scr == SCR_CHANNEL && ui_channel_wants_star()) &&\t// * types the row's key
#endif
#if CONFIG_CW
\t\t\tstack[sp].scr != SCR_RTTY_RX && stack[sp].scr != SCR_PSK_RX &&
\t\t\tstack[sp].scr != SCR_MORSE && stack[sp].scr != SCR_DATA_KB && stack[sp].scr != SCR_TG_DIAL &&
#endif""",
    )

    # Mini Home audio waterfall helpers (reuses audio_hist & heat[8] palette)
    _edit(
        tree,
        "core/ui/ui_menus.c",
        "static uint8_t audio_next, audio_count, audio_seq, audio_epoch, spec_decay;",
        "static uint8_t audio_next, audio_count, audio_seq, audio_epoch, spec_decay;\n"
        "static bool home_wf_on, home_wf_capturing, home_wf_loaded;",
    )
    home_wf_helpers = """
bool ui_home_wf_active(void)
{
    if (!home_wf_loaded) {
        home_wf_loaded = true;
        home_wf_on = ui_svc_setting_get(UI_SET_HOME_WF) != 0;
    }
    const radio_view_t *v = ui_view();
    if (!home_wf_on || v == NULL) return false;
    bool held = v->scan && (v->scan_phase == SCAN_PH_HOLD || v->scan_phase == SCAN_PH_PAUSED);
    return (held || (!v->scan && !ui_st.dual.on)) && !v->bcast &&
           !v->am_unavailable && v->ch.mode == RADIO_MODE_FM && !v->hotspot &&
           (v->state == RS_IDLE || v->state == RS_RX) &&
           !v->cw.preview && !v->cw.key_armed && !v->cw.rf_tx &&
           (!v->cw.active || v->cw.data_rx == 7u);
}

void ui_home_wf_toggle(void)
{
    if (!home_wf_loaded) {
        home_wf_loaded = true;
        home_wf_on = ui_svc_setting_get(UI_SET_HOME_WF) != 0;
    }
    home_wf_on = !home_wf_on;
    ui_svc_setting_set(UI_SET_HOME_WF, home_wf_on ? 1 : 0);
    if (!home_wf_on && home_wf_capturing) {
        if (ui_view()->cw.active && ui_view()->cw.data_rx == 7u)
            radio_req_cw(CW_RX_STOP, 0, 0);
        home_wf_capturing = false;
    }
    ui_toast(home_wf_on ? "Mini waterfall: ON" : "Mini waterfall: OFF");
    ui_dirty();
}

void ui_home_wf_sync(bool on_home)
{
    static uint32_t last_try_ms;
    const radio_view_t *v = ui_view();
    if (ui_frame()->scr == SCR_AUDIO_FFT) {
        /* Full-screen Audio waterfall owns the capture session. */
        home_wf_capturing = false;
        return;
    }
    bool running = v->cw.active && v->cw.data_rx == 7u;
    bool want = on_home && ui_home_wf_active();
    if (want && !running) {
        uint32_t now = hal_millis();
        if (!v->cw.active && (now - last_try_ms >= 500u || last_try_ms == 0u)) {
            last_try_ms = now != 0u ? now : 1u;
            audio_seq = v->cw.audio_fft_seq;
            audio_epoch = v->cw.audio_fft_epoch;
            audio_hz = v->ch.rx_hz;
            audio_am = v->am;
            audio_bw = v->ch.bw;
            radio_req_cw(CW_RX_AUDIO_FFT_START, 0, 0);
            home_wf_capturing = true;
        }
    } else if (!want && home_wf_capturing) {
        if (running)
            radio_req_cw(CW_RX_STOP, 0, 0);
        home_wf_capturing = false;
    } else if (running) {
        home_wf_capturing = true;
    }
}

void ui_home_wf_draw(void)
{
    if (!ui_home_wf_active()) return;
    const radio_view_t *v = ui_view();
    if (audio_hz != v->ch.rx_hz || audio_am != v->am || audio_bw != v->ch.bw) {
        audio_hz = v->ch.rx_hz;
        audio_am = v->am;
        audio_bw = v->ch.bw;
        audio_next = audio_count = 0;
        audio_seq = v->cw.audio_fft_seq;
        audio_epoch = v->cw.audio_fft_epoch;
        memset(spec_smooth, 0, sizeof spec_smooth);
        memset(spec_peak, 0, sizeof spec_peak);
    }
    if (v->cw.active && v->cw.data_rx == 7u && v->cw.audio_fft_seq != audio_seq) {
        uint8_t delta = (uint8_t)(v->cw.audio_fft_seq - audio_seq);
        uint8_t valid = v->cw.audio_fft_valid;
        if (v->cw.audio_fft_epoch != audio_epoch) {
            audio_next = audio_count = 0;
            audio_epoch = v->cw.audio_fft_epoch;
            delta = valid;
        }
        if (delta > valid) delta = valid;
        if (delta > 8u) delta = 8u;
        uint8_t first = (uint8_t)(v->cw.audio_fft_seq - delta);
        while (delta--) {
            memcpy(audio_hist[audio_next], v->cw.audio_fft_rows[first++ & 7u], 48);
            audio_next = (uint8_t)((audio_next + 1u) % AUDIO_HIST_ROWS);
            if (audio_count < AUDIO_HIST_ROWS) ++audio_count;
        }
        audio_seq = v->cw.audio_fft_seq;
    }
    static const color_t heat[8] = {
        RGB565(0,0,16), RGB565(0,16,80), RGB565(0,56,168), RGB565(0,144,224),
        RGB565(0,216,200), RGB565(96,240,64), RGB565(255,208,0), RGB565(255,40,0)
    };
    gfx_reserve_colors(heat, 8);
    int w = gfx_width();
    int total_h = 46;
    int bottom = ui_layout.hint_y - 1;
    int top = bottom - total_h;
    if (w < 96 || top < 60) return;
    int trace = 14, base = top + trace - 1, water = base + 2, wh = bottom - water;
    const unsigned bins = 96u;
    gfx_fill(0, top, w, total_h, heat[0]);
    gfx_hline(0, top, w, RGB565(64,88,120));
    gfx_hline(0, base, w, RGB565(64,88,120));
    int span_x = w > 1 ? w - 1 : 1;
    int lut_w = w <= 320 ? w : 320;
    if (wf_lut_w != lut_w) {
        for (int px = 0; px < lut_w; ++px) {
            unsigned pos = (unsigned)px * (bins - 1u) * 256u / (unsigned)span_x;
            wf_lut_b0[px] = (uint8_t)(pos >> 8);
            wf_lut_f[px] = (uint8_t)(pos & 255u);
        }
        wf_lut_w = lut_w;
    }
    if (audio_count && v->cw.samples_live) {
        const uint8_t *row = audio_hist[(audio_next + AUDIO_HIST_ROWS - 1u) % AUDIO_HIST_ROWS];
        for (unsigned b = 0; b < bins; ++b) {
            unsigned q = (row[b / 2u] >> ((b & 1u) * 4u)) & 15u;
            spec_smooth[b] = (uint8_t)(q >= spec_smooth[b] ? q : (q + spec_smooth[b]) / 2u);
        }
        int th = trace - 2;
        for (int px = 0; px < lut_w; ++px) {
            unsigned b0 = wf_lut_b0[px], f0 = wf_lut_f[px];
            unsigned b1 = b0 + 1u < bins ? b0 + 1u : b0;
            unsigned s0 = spec_smooth[b0], s1 = spec_smooth[b1];
            unsigned sv = (s0 * (256u - f0) + s1 * f0) >> 8;
            int sh = (int)(sv * (unsigned)th / 15u);
            if (sh > 0) {
                int sy = base - sh;
                gfx_vline(px, sy, sh, RGB565(24,72,168));
                gfx_fill(px, sy, 1, 1, RGB565(200,248,255));
            }
        }
    }
    unsigned show = (unsigned)wh < audio_count ? (unsigned)wh : audio_count;
    for (unsigned r = 0; r < show; ++r) {
        int y = water + (int)r;
        const uint8_t *row = audio_hist[(audio_next + AUDIO_HIST_ROWS - 1u - r) % AUDIO_HIST_ROWS];
        for (int px = 0; px < lut_w; ++px) {
            unsigned b0 = wf_lut_b0[px], f0 = wf_lut_f[px];
            unsigned b1 = b0 + 1u < bins ? b0 + 1u : b0;
            unsigned q0 = (row[b0 / 2u] >> ((b0 & 1u) * 4u)) & 15u;
            unsigned q1 = (row[b1 / 2u] >> ((b1 & 1u) * 4u)) & 15u;
            unsigned vq = (q0 * (256u - f0) + q1 * f0 + 128u) >> 8;
            unsigned ci = vq > 14u ? 7u : (vq + 1u) >> 1;
            if (ci) gfx_fill(px, y, 1, 1, heat[ci]);
        }
    }
}
"""
    _edit(
        tree,
        "core/ui/ui_menus.c",
        "static const ui_scr_def_t audio_fft_screen={",
        home_wf_helpers + "\nstatic const ui_scr_def_t audio_fft_screen={",
    )

    # Hook mini Home waterfall draw, long-# toggle, and smooth refresh into ui_app.c
    _edit(
        tree,
        "core/ui/ui_app.c",
        "\tui_draw_home(view, &ui_st);",
        "\tui_draw_home(view, &ui_st);\n#if CONFIG_CW\n\tui_home_wf_draw();\n#endif",
    )
    _edit(
        tree,
        "core/ui/ui_app.c",
        """\tif (ev->action == ACT_CONTEXT && ev->gesture == GESTURE_LONG) {
\t\tif (!CONFIG_DMR || view->ch.mode != RADIO_MODE_DMR)
\t\t\tui_toast(TR(TALK_WHY_DMR_CHANNELS_ONLY, "Talk target: DMR channels only"));""",
        """\tif (ev->action == ACT_CONTEXT && ev->gesture == GESTURE_LONG) {
#if CONFIG_CW
\t\tif (stack[sp].scr == SCR_HOME && view->ch.mode == RADIO_MODE_FM && view->state != RS_TX) {
\t\t\tui_home_wf_toggle();
\t\t\treturn;
\t\t}
#endif
\t\tif (!CONFIG_DMR || view->ch.mode != RADIO_MODE_DMR)
\t\t\tui_toast(TR(TALK_WHY_DMR_CHANNELS_ONLY, "Talk target: DMR channels only"));""",
    )
    _edit(
        tree,
        "core/ui/ui_app.c",
        "\tfast = fast || (stack[sp].scr == SCR_HOME && ui_factory_scroll_active());\n#endif",
        "\tfast = fast || (stack[sp].scr == SCR_HOME && ui_factory_scroll_active());\n#endif\n"
        "#if CONFIG_CW\n"
        "\tui_home_wf_sync(stack[sp].scr == SCR_HOME);\n"
        "\tfast = fast || (stack[sp].scr == SCR_HOME && ui_home_wf_active());\n"
        "#endif",
    )


def integrate(tree):
    _patch_hrc_afsk(tree)
    _patch_radio_sm(tree)
    _patch_ui(tree)
    print("Data TX: RTTY FSK, BPSK31/63/125, CW TX + onscreen keyboard (SPC/DEL/CLR/SEND) + T9 enabled")
