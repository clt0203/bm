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
	bool sm_is_first_poweron_entry;
	uint8_t sm_poweron_idle_tick;
	uint8_t sm_flash_click;
	uint8_t sm_fault_code;
	uint8_t sm_fault_code_anim;
	uint8_t sm_fault_code_anim_tick;
	uint8_t sm_self_balance_anim_tick;
	uint8_t sm_fault_runtime;
	uint8_t sm_charging_anim;
	bool sm_no_save;
};

enum fault_code {
	f_utc = 1,	 // 充电低温保护
	f_otc,		 // 充电高温保护
	f_utd,		 // 放电低温保护
	f_otd,		 // 放电高温保护
	f_hv,		 // 过压保护
	f_lv,		 // 欠压保护
	f_ocd1,		 // 放电过流1保护(30A 2S)
	f_ocd2,		 // 放电过流2保护(20A 1S)
	f_occ,		 // 充电过流保护
	f_sc,		 // 短路保护
	f_pf,		 // 异常高压保护（>4300mv）
	f_afe_err,	 // AFE通讯异常
	f_afe_alarm_err, // AFE ALARM脚无响应
	f_cell_diff,	 // 电芯压差大于500mv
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
