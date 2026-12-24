#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Loop the generated HRC7000 modulator into the PCM receivers, without RF."""
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
TREE = HERE.parents[1] / "build/current-modem-free"


def main():
    src = (TREE / "platform/hrc7000/hrc_afsk.c").read_text()
    core = (TREE / "core/radio/radio_sm.c").read_text()
    # Bind these vectors to the exact tables, initialization and synth used by
    # the firmware. Fail if the boundary with the hardware driver changes.
    impl = src[src.index("static const uint8_t *tones;"):src.index("static bool routed;")]
    start = core.index("static const uint16_t rt_baud")
    presets = core[start:core.index("uint8_t reason = tx_check(sm);", start)]
    init = src[src.index("tones = t;"):src.index("int32_t a = (int32_t)level")]
    c=r'''
#include <stdio.h>
#include <string.h>
#include "rtty_rx.c"
#include "psk31_rx.c"
#include "pc_data_tx.inc"
'''+impl+'''
int main(void) {
    '''+presets+r'''
    int errors=0;
    for (unsigned psk=0;psk<=1;psk++) for (unsigned preset=0;preset<5;preset++) {
      uint8_t buf[128];
      const char *text="CQ DE W1AW 73";
      nbits=psk?pc_psk_tx_encode(text,pc_psk_tx_vc,buf,sizeof buf):pc_rtty_tx_encode(text,buf,sizeof buf);
      rt_t rt; psk_t ps;
      rt_set_preset(&rt,preset); psk_set_preset(&ps,preset);
      uint16_t baud=psk?ps_baud[preset]:rt_baud[preset];
      uint16_t mark=psk?ps_hz[preset]:rt_mark[preset];
      uint16_t space=psk?mark:rt_space[preset];
      bool ok_psk=psk; const uint8_t *t=buf; uint16_t n=nbits;
      '''+init+r'''
      amp=450;
      int16_t pcm[32]; char got[80]={0}; unsigned len=0;
      size_t count;
      while((count=tx_mod_data(pcm,32))) {
        for(size_t i=0;i<count;i++){
          int c=psk?psk31_feed(&ps,pcm[i]):rt_feed(&rt,pcm[i]);
          if (c>0 && len<sizeof got - 1) got[len++]=c;
        }
      }
      printf("%s preset %u: '%s'\n",psk?"PSK":"RTTY",preset,got);
      errors+=strcmp(got,text)!=0;
    }
    return errors;
}
'''

    with tempfile.TemporaryDirectory(prefix="dm32-loopback-") as work:
        source = Path(work) / "test.c"
        exe = Path(work) / "test"
        source.write_text(c)
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=undefined",
                        "-fno-sanitize-recover=all", "-O2", "-I", HERE, "-I", TREE / "core/radio",
                        source, "-o", exe], check=True)
        subprocess.run([exe], check=True, timeout=30)


if __name__ == "__main__":
    main()
