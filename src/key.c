#include "can.h"
#include "key.h"
#include "state.h"
#include <battery_manager_system/ddt_bms.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>

#define LOG_LEVEL CONFIG_BMS_DDT_LOG_LEVEL
#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(key);

const struct gpio_dt_spec pwrkey  = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), pwr_key_gpios);
const struct gpio_dt_spec pwrhold = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), pwr_hold_gpios);

static void pwr_key_long_press_cb(struct k_timer *timer)
{
	void *data = k_timer_user_data_get(timer);
	struct bms_t *bms = (struct bms_t *)data;

	k_work_submit(&bms->key_long_press_work);
}
K_TIMER_DEFINE(long_press_dect, pwr_key_long_press_cb, NULL);

static void shake_cb(struct k_timer *timer)
{
	void *data = k_timer_user_data_get(timer);
	struct bms_t *bms = (struct bms_t *)data;

	k_work_submit(&bms->key_click_work);
}
K_TIMER_DEFINE(shake_dect, shake_cb, NULL);

void power_switch(bool enable)
{
	if (enable) {
		gpio_pin_set_dt(&pwrhold, 1);
	} else {
		gpio_pin_set_dt(&pwrhold, 0);
	}
}

static void pwr_key_callback(const struct device *port, struct gpio_callback *cb, uint32_t pins)
{
	ARG_UNUSED(port);
	ARG_UNUSED(cb);
	ARG_UNUSED(pins);
	struct bms_t *bms = CONTAINER_OF(cb, struct bms_t, key_pwrkey_cb_data);

	int pwr_key_active = gpio_pin_get_dt(&pwrkey);
	if (pwr_key_active) {

		k_timer_start(&shake_dect, K_MSEC(50), K_NO_WAIT);
		
	} else {

		if (bms_get_state(bms) == BMS_FLASH_STATE) {
			bms->sm_flash_click = 0;
		}

		bms_set_state(bms,BMS_SHUTDOWN_STATE);
		k_timer_stop(&long_press_dect);
		k_timer_stop(&shake_dect);
		
	}
}

static void click_worker(struct k_work *work)
{
	struct bms_t *bms = CONTAINER_OF(work, struct bms_t, key_click_work);

	LOG_DBG("click:%d", bms_get_state(bms));
	make_pack_to_send(bms, CMD_KEY_TEST, 0, NULL);

	if (bms_get_state(bms) == BMS_INIT_STATE) {

		bms->sm_init_tick = 0;
		k_timer_start(&long_press_dect, K_MSEC(100), K_NO_WAIT);

	} else if (bms_get_state(bms) == BMS_POWERON_STATE || bms_get_state(bms) == BMS_FAULT_STATE) {

		bms->sm_flash_click = 1;
		bms_set_state(bms, BMS_FLASH_STATE);

	} else if (bms_get_state(bms) == BMS_FLASH_STATE) {

		bms->sm_flash_click = 1;
		k_timer_start(&long_press_dect, K_MSEC(100), K_NO_WAIT);

	}
}

static void long_press_worker(struct k_work *work)
{
	struct bms_t *bms = CONTAINER_OF(work, struct bms_t, key_long_press_work);

	LOG_DBG("long press");

	if (bms_get_state(bms) == BMS_INIT_STATE) 		  {

		bms_set_state(bms, BMS_POWERON_ANIM_STATE);

	} else if (bms_get_state(bms) == BMS_FLASH_STATE) {

		bms_set_state(bms, BMS_SHUTDOWN_STATE);

	}
}

int key_init(struct bms_t *bms)
{
	int ret = 0;
	LOG_DBG("%s", __func__);

	ret = gpio_is_ready_dt(&pwrkey);
	if (!ret) {
		LOG_ERR("Error: pwrkey device %s is not ready", pwrkey.port->name);
		return ret;
	}

	ret = gpio_pin_configure_dt(&pwrkey, GPIO_INPUT);
	if (ret != 0) {
		LOG_ERR("Error %d: failed to configure %s pin %d", ret, pwrkey.port->name, pwrkey.pin);
		return ret;
	}

	ret = gpio_pin_interrupt_configure_dt(&pwrkey, GPIO_INT_EDGE_BOTH);
	if (ret != 0) {
		LOG_INF("Error %d: failed to configure interrupt on %s pin %d", ret, pwrkey.port->name, pwrkey.pin);
		return ret;
	}

	k_timer_user_data_set(&long_press_dect, (void *)bms);
	k_timer_user_data_set(&shake_dect, (void *)bms);

	k_work_init(&bms->key_click_work, click_worker);
	k_work_init(&bms->key_long_press_work, long_press_worker);
	
	gpio_init_callback(&bms->key_pwrkey_cb_data, pwr_key_callback, BIT(pwrkey.pin));
	gpio_add_callback(pwrkey.port, &bms->key_pwrkey_cb_data);

	if (gpio_pin_get_dt(&pwrkey)) {
		pwr_key_callback(NULL, NULL, 0);
	}

	ret = gpio_is_ready_dt(&pwrhold);

	if (!ret) {
		LOG_ERR("Error: pwrkey device %s is not ready", pwrhold.port->name);
		return ret;
	}

	ret = gpio_pin_configure_dt(&pwrhold, GPIO_OUTPUT_ACTIVE);

	if (ret != 0) {
		LOG_ERR("Error %d: failed to configure %s pin %d", ret, pwrhold.port->name, pwrhold.pin);
		return ret;
	}
	return ret;
}
