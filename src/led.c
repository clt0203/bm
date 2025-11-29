#include "led.h"

#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>

#define LOG_LEVEL CONFIG_BMS_DDT_LOG_LEVEL
#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(led);

#ifndef ARRAY_COUNT
#define ARRAY_COUNT(x) ((sizeof(x)) / (sizeof(x[0])))
#endif

static const struct gpio_dt_spec leds[] = {
	GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), led_p12_gpios),
	GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), led_p34_gpios),
	GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), led_p56_gpios),
	GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), led_p78_gpios),
	GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), led_alarm_gpios),
};


void led_init(struct bms_t *bms)
{
	int ret = 0;
	for (int i = 0; i < ARRAY_COUNT(leds); i++) {
		
		ret = gpio_is_ready_dt(&leds[i]);
		if (!ret) {
			LOG_ERR("Error: led device %s is not ready\n", leds[i].port->name);
			return;
		}

		ret = gpio_pin_configure_dt(&leds[i], GPIO_OUTPUT_ACTIVE);
		if (ret < 0) {
			LOG_ERR("Error %d: failed to configure %s pin %d\n", ret,leds[i].port->name, leds[i].pin);
			return;
		}
		
	}
	
	led_set_state(4,true);
}

void led_set_state(int idx, bool state)
{
	//change io output ways(source->sink) : 2025/10/11
	if (state == true) {
		gpio_pin_set_dt(&leds[idx], 0);
	} else {
		gpio_pin_set_dt(&leds[idx], 1);
	}
}

void led_set_toggle(int idx)
{
	gpio_pin_toggle_dt(&leds[idx]);
}

void led_display_soc(int soc)
{
	soc = soc > 100 ? 100 : soc;
	soc = soc < 0 ? 0 : soc;
	if (soc <= 10) {
		led_set_state(0, false);
		led_set_state(1, false);
		led_set_state(2, false);
		led_set_state(3, false);
	} else if (soc > 10 && soc <= 32) {
		led_set_state(0, true);
		led_set_state(1, false);
		led_set_state(2, false);
		led_set_state(3, false);
	} else if (soc > 32 && soc <= 54) {
		led_set_state(0, true);
		led_set_state(1, true);
		led_set_state(2, false);
		led_set_state(3, false);
	} else if (soc > 54 && soc <= 76) {
		led_set_state(0, true);
		led_set_state(1, true);
		led_set_state(2, true);
		led_set_state(3, false);
	} else if (soc > 76 && soc <= 100) {
		led_set_state(0, true);
		led_set_state(1, true);
		led_set_state(2, true);
		led_set_state(3, true);
	}
}

void led_self_balance(int tick)
{
	tick = tick > 100 ? 100 : tick;
	tick = tick < 0 ? 0 : tick;

	if(tick <= 1){
		led_set_state(0, true);
		led_set_state(1, false);
		led_set_state(2, false);
		led_set_state(3, true);
	}else if((tick > 1)&&(tick <= 2)){
		led_set_state(0, false);
		led_set_state(1, true);
		led_set_state(2, true);
		led_set_state(3, false);
	}else{
		led_set_state(0, false);
		led_set_state(1, false);
		led_set_state(2, false);
		led_set_state(3, false);
	}
}