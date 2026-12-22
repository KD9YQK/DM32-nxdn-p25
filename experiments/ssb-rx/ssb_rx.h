// SPDX-License-Identifier: MIT
#ifndef DM32_SSB_RX_H
#define DM32_SSB_RX_H
#include <stdint.h>
#include <stdbool.h>
// Input contract: 8000 complex pairs/sec, I+jQ, positive frequency is USB.
// Initialize once per capture, reset on gaps, mode changes or retunes.
typedef struct {
    int16_t i[97],q[97];
    uint16_t phase,step;
    uint8_t pos;
    bool lsb;
} ssb_rx;
bool ssb_init(ssb_rx *s,bool lsb,int trim_hz);
int16_t ssb_sample(ssb_rx *s,int16_t i,int16_t q);
#endif
