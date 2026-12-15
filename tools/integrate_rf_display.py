#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Add graphical RF view to the existing Frequency Scan active menu."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def replace(s, old, new):
    if s.count(old) != 1:
        raise RuntimeError('RF display anchor missing/ambiguous: ' + old)
    return s.replace(old, new)

def integrate_display(tree, files):
    def edit(rel, old, new):
        p=tree/rel
        s=files[p] if p in files else p.read_text()
        files[p]=replace(s,old,new)

    edit('core/ui/ui_nav.h','\n\tSCR_COUNT',
         '\n#if CONFIG_MONITOR_SCAN\n\tSCR_RF_WATERFALL,\n#endif\n\tSCR_COUNT')
    p='core/ui/ui_menus.c'
    edit(p,'static uint16_t monitor_count(void)\n{',
         'static uint16_t monitor_base_count(void)\n{')
    # Preserve existing row indices, especially Auto Digital metadata.
    edit(p,'static void monitor_config_item(uint16_t i, ui_item_t *it)',
         'static uint16_t monitor_count(void)\n{\n'
         '\treturn monitor_base_count() + (monitor_active() && !ui_view()->monitor_scan.restore_fault &&\n'
         '\t\tui_view()->monitor_scan.spectrum_bins >= 2u);\n'
         '}\n\nstatic void monitor_config_item(uint16_t i, ui_item_t *it)')
    edit(p,'static void monitor_item(uint16_t i, ui_item_t *it)\n{',
         'static void monitor_item(uint16_t i, ui_item_t *it)\n{\n'
         '\tif (i == monitor_base_count() && i < monitor_count()) {\n'
         '\t\tstr_copy(it->label, sizeof it->label, "RF waterfall");\n\t\treturn;\n\t}')
    edit(p,'static void monitor_select(uint16_t i, bool hold)\n{',
         'static void monitor_select(uint16_t i, bool hold)\n{\n'
         '\tif (i == monitor_base_count() && i < monitor_count()) {\n'
         '\t\tui_push(SCR_RF_WATERFALL, 0);\n\t\treturn;\n\t}')
    edit(p,'static const ui_scr_def_t monitor_scan_screen = {',
         '#include "rf_waterfall.inc"\n\nstatic const ui_scr_def_t monitor_scan_screen = {')
    edit(p,'[SCR_MONITOR_SCAN] = &monitor_scan_screen,',
         '[SCR_MONITOR_SCAN] = &monitor_scan_screen,\n\t[SCR_RF_WATERFALL] = &rf_waterfall_screen,')
    files[tree/'core/ui/rf_waterfall.inc']=(ROOT/'experiments/signal-tools/rf_waterfall_ui.inc').read_text()
    print('Modem-free monitor: RF waterfall graphical view')

