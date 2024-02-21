#pragma once
#include "state.h"

#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>

int key_init(struct bms_t *bms);
void power_switch(bool enable);