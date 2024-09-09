#pragma once

#include "state.h"

void led_init(struct bms_t *bms);
void led_set_state(int idx, bool state);
void led_display_soc(int soc);
void led_set_toggle(int idx);
void led_self_balance(int tick);