#pragma once

#include "ring.h"

#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/kernel.h>
#include <zephyr/smf.h>

struct bms_t {
	struct smf_ctx ctx;
	const struct device *dev;
	struct gpio_callback key_pwrkey_cb_data;
	struct k_work key_click_work;
	struct k_work key_long_press_work;
	uint32_t sync_timestamp;
	uint32_t uuid[3];
	int can_id;
	int can_id_online_tick;
	struct ring_buf can_tx_rb;

	struct k_timer sm_timer;
	uint32_t sm_frequency;
	uint32_t sm_cycle_count;
	uint8_t sm_init_tick;
	uint8_t sm_poweron_anim_tick;
	uint8_t sm_poweron_idle_tick;
	uint8_t sm_flash_click;
	uint8_t sm_fault_code;
	uint8_t sm_fault_code_anim;
	uint8_t sm_fault_code_anim_tick;
	uint8_t sm_charging_anim;
	bool sm_no_save;
};

enum fault_code {
	f_hv = 1,
	f_lv,
	f_ocd1,
	f_ocd2,
	f_occ,
	f_sc,
	f_pf,
	f_utc,
	f_otc,
	f_utd,
	f_otd,
	f_afe_err,
	f_afe_alarm_err,
	f_cell_diff,
};

enum bms_state_t {
	BMS_INIT_STATE,
	BMS_POWERON_ANIM_STATE,
	BMS_POWERON_STATE,
	BMS_CHARGING_STATE,
	BMS_FAULT_STATE,
	BMS_FLASH_STATE,
	BMS_SHUTDOWN_STATE,
	BMS_STATE_COUNT
};

void bms_sm_init(struct bms_t *bms, const enum bms_state_t state);
void bms_set_state(const struct bms_t *bms, const enum bms_state_t state);
enum bms_state_t bms_get_state(struct bms_t *bms);
