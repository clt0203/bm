#include "can.h"
#include "key.h"
#include "led.h"
#include "state.h"
#include "store.h"

#include <battery_manager_system/ddt_bms.h>
#include <battery_manager_system/drivers/afe/afe.h>
#include <battery_manager_system/dts/ddt_bms_define.h>

#define LOG_LEVEL CONFIG_BMS_DDT_LOG_LEVEL
#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(sm);

#define MAX_FREQUENCY 1000

static struct k_work_q bms_work_q;

K_THREAD_STACK_DEFINE(bms_stack_area, 512);

static struct bms_work_t {
	struct k_work work;
	struct bms_t *bms;
} bms_work;

static inline void runtime(struct bms_t *bms)
{
	struct afe_ddt_data *data = bms->dev->data;
	struct afe_last_info *bms_last_info = &data->last_info;

	static int tick = 0;
	tick += MAX_FREQUENCY / bms->sm_frequency;
	if (tick >= MAX_FREQUENCY) {
		tick -= MAX_FREQUENCY;
		bms_last_info->runtime++;
	}
}

static inline void idle_check(struct bms_t *bms)
{

	struct afe_ddt_data *data = bms->dev->data;
	// struct afe_sys_info *bms_info = &data->info;
	static int tick = 0, full_discharge_shutdown_tick;

	tick += MAX_FREQUENCY / bms->sm_frequency;
	if (tick >= MAX_FREQUENCY) {
		tick -= MAX_FREQUENCY;
		// if (bms_info->current == 0 && bms->can_id == CANID_UNKNOWM) {
		// 	if (bms->sm_poweron_idle_tick++ > 60) {
		// 		bms_set_state(bms, BMS_SHUTDOWN_STATE);
		// 	}
		// } else {
		// 	bms->sm_poweron_idle_tick = 0;
		// }
		if (data->info.pack_stat.bits.full_discharge == 1) {
			if (++full_discharge_shutdown_tick > 5) {
				bms_set_state(bms, BMS_SHUTDOWN_STATE);
			}
		}
	}
}

static inline void fault_check(struct bms_t *bms)
{
	struct afe_ddt_data *data = bms->dev->data;
	struct afe_sys_info *bms_info = &data->info;
	int max = data->info.cell_vol_max;
	int min = data->info.cell_vol_min;

	if (bms_info->bat_stat.bits.high_vol) {
		bms->sm_fault_code = f_hv;
	} else if (bms_info->bat_stat.bits.low_vol) {
		bms->sm_fault_code = f_lv;
	} else if (bms_info->bat_stat.bits.dischg_over_cur1) {
		bms->sm_fault_code = f_ocd1;
	} else if (bms_info->bat_stat.bits.dischg_over_cur2) {
		bms->sm_fault_code = f_ocd2;
	} else if (bms_info->bat_stat.bits.chg_over_cur) {
		bms->sm_fault_code = f_occ;
	} else if (bms_info->bat_stat.bits.short_cur) {
		bms->sm_fault_code = f_sc;
	} else if (bms_info->bat_stat.bits.sec_protect) {
		bms->sm_fault_code = f_pf;
	} else if (bms_info->bat_stat.bits.charge_low_temp) {
		// if (bms_info->pack_stat.bits.dsging == 0) {
		// 	bms->sm_fault_code = f_utc;
		// } else {
		// 	bms->sm_fault_code = 0;
		// }
	} else if (bms_info->bat_stat.bits.charge_over_temp) {
		// if (bms_info->pack_stat.bits.dsging == 0) {
		// 	bms->sm_fault_code = f_otc;
		// } else {
		// 	bms->sm_fault_code = 0;
		// }
	} else if (bms_info->bat_stat.bits.discharge_low_temp) {
		bms->sm_fault_code = f_utd;
	} else if (bms_info->bat_stat.bits.discharge_over_temp) {
		bms->sm_fault_code = f_otd;
	} else if (bms_info->pack_stat.bits.afe_err) {
		bms->sm_fault_code = f_afe_err;
	} else if (bms_info->pack_stat.bits.afe_alarm_err) {
		bms->sm_fault_code = f_afe_alarm_err;
	} else if (max - min > 500) {
		bms->sm_fault_code = f_cell_diff;
	} else {
		bms->sm_fault_code = 0;
	}

	if (bms_get_state(bms) == BMS_POWERON_STATE || bms_get_state(bms) == BMS_FLASH_STATE) {
		if (bms->sm_fault_code)
			bms_set_state(bms, BMS_FAULT_STATE);
	} else if (bms_get_state(bms) == BMS_FAULT_STATE) {
		if (bms->sm_fault_code == 0 && bms->sm_fault_runtime)
			bms_set_state(bms, BMS_POWERON_STATE);
	}
}

static void canid_check(struct bms_t *bms)
{
	static bool is_checked = false;

	if (bms->can_id != CANID_UNKNOWM) {
		bms->can_id_online_tick += MAX_FREQUENCY / bms->sm_frequency;
		if (bms->can_id_online_tick >= MAX_FREQUENCY && is_checked == false) {
			is_checked = true;
			bms->can_id_online_tick = 0;
			bms_chgmos_opt(bms->dev, true);
			bms_dsgmos_opt(bms->dev, true);
		}
	} else {
		is_checked = false;
		bms->can_id_online_tick = 0;
		bms_chgmos_opt(bms->dev, false);
		bms_dsgmos_opt(bms->dev, false);
	}
}

void bms_set_frequency(struct bms_t *bms, uint32_t frequency)
{
	frequency = frequency > MAX_FREQUENCY ? MAX_FREQUENCY : frequency;
	bms->sm_frequency = frequency;
	bms->sm_cycle_count = 0;

	LOG_DBG("%s: %d", __func__, frequency);

	k_timer_start(&bms->sm_timer, K_NO_WAIT, K_USEC(1000000 / bms->sm_frequency));
}

static void bms_init_entry(void *obj)
{
	struct bms_t *bms = (struct bms_t *)obj;
	struct afe_ddt_data *data = bms->dev->data;

	bms->sm_is_first_poweron_entry = true;
	LOG_DBG("%s", __func__);
	led_display_soc(data->info.remain_soc);
	bms_set_frequency(bms, 1);
}

static void bms_init_run(void *obj)
{
	struct bms_t *bms = (struct bms_t *)obj;
	struct afe_ddt_data *data = bms->dev->data;

	if (bms->sm_init_tick++ > 5)
		power_switch(false);

	led_display_soc(data->info.remain_soc);
}

static void bms_init_exit(void *obj)
{
	LOG_DBG("%s", __func__);
}

static void bms_poweron_anim_entry(void *obj)
{
	struct bms_t *bms = (struct bms_t *)obj;

	LOG_DBG("%s", __func__);

	bms_set_frequency(bms, 100);
}

static void bms_poweron_anim_run(void *obj)
{
	struct bms_t *bms = (struct bms_t *)obj;

	if (bms->sm_poweron_anim_tick < 100) {
		bms->sm_poweron_anim_tick++;
		led_display_soc(bms->sm_poweron_anim_tick);
	} else {
		// TODO: poweroff when soc equarl less than 10. by zhengweiming
		bms_set_state(bms, BMS_POWERON_STATE);
	}
}

static void bms_poweron_entry(void *obj)
{
	struct bms_t *bms = (struct bms_t *)obj;
	struct afe_ddt_data *data = bms->dev->data;
	const struct afe_ddt_cfg *afe_cfg = bms->dev->config;
	bms->sm_self_balance_anim_tick = 0;

	LOG_DBG("%s", __func__);

	bms_set_frequency(bms, 1);

	fault_check(bms);
	if (bms->sm_fault_code == 0) {
		if ((data->info.remain_soc < afe_cfg->ultra_low_soc_battery_protection_threshold) && (data->info.pack_stat.bits.chging == 0) &&
		    (bms->sm_is_first_poweron_entry == true)) {
			bms->sm_no_save = true;
			bms_set_state(bms, BMS_SHUTDOWN_STATE);
		} else {
			bms_chgmos_opt(bms->dev, true);
			bms_dsgmos_opt(bms->dev, true);
		}
	}
	bms->sm_is_first_poweron_entry = false;
}

static void bms_poweron_run(void *obj)
{
	struct bms_t *bms = (struct bms_t *)obj;
	struct afe_ddt_data *data = bms->dev->data;
	const struct afe_ddt_cfg *afe_cfg = bms->dev->config;
	struct afe_sys_info *bms_info = &data->info;
	int max = data->info.cell_vol_max;
	int min = data->info.cell_vol_min;
	int balance_voltage_diff = afe_cfg->balance_voltage_diff;

	// limit balance start time
	// if(data->info.pack_stat.bits.chging){
	// 	led_display_soc(bms->sm_charging_anim);
	// 	bms_set_state(bms, BMS_CHARGING_STATE);
	// }else if ((data->info.remain_soc) > (afe_cfg->self_balancing_soc_enabled_threshold) &&
	// 	(data->info.temperature1 < (afe_cfg->self_balancing_temperature_enabled_threshold)) &&
	// 	(data->info.temperature2 < (afe_cfg->self_balancing_temperature_enabled_threshold)) &&
	// 	(data->info.temperature3 < (afe_cfg->self_balancing_temperature_enabled_threshold)) &&
	// 	((max - min) > (balance_voltage_diff)) && (data->info.pack_stat.bits.dsging == 0)) {
	// 		led_self_balance(bms->sm_self_balance_anim_tick);
	// 		bms->sm_self_balance_anim_tick++;
	// 		if(bms->sm_self_balance_anim_tick > 2){
	// 			bms->sm_self_balance_anim_tick = 0;
	// 		}	
	// }

	led_display_soc(data->info.remain_soc);

	if(data->info.pack_stat.bits.chging){
		bms_set_state(bms, BMS_CHARGING_STATE);
	}

	if((data->info.pack_stat.bits.dsging)&&(data->info.remain_soc < afe_cfg->ultra_low_soc_battery_protection_threshold)){
		bms_set_state(bms, BMS_SHUTDOWN_STATE);
	}


	idle_check(bms);
	fault_check(bms);
	runtime(bms);
	canid_check(bms);
}

static void bms_charging_entry(void *obj)
{
	struct bms_t *bms = (struct bms_t *)obj;
	bms->sm_charging_anim = 0;
	LOG_DBG("%s", __func__);

	bms_set_frequency(bms, 40);
	bms_soc_reset(bms->dev);
}

static void bms_charging_run(void *obj)
{
	struct bms_t *bms = (struct bms_t *)obj;
	struct afe_ddt_data *data = bms->dev->data;
	struct afe_sys_info *bms_info = &data->info;
	uint8_t anim_range[] = {32, 54, 76, 100};
	uint8_t anim_soc = 32;
	for (int i = 0; i < sizeof(anim_range); i++) {
		if (bms_info->remain_soc <= anim_range[i]) {
			anim_soc = anim_range[i];
			break;
		}
	}

	led_display_soc(bms->sm_charging_anim);

	if (++bms->sm_charging_anim > anim_soc)
		bms->sm_charging_anim = 0;

	if (bms_info->pack_stat.bits.chging == 0) {
		bms_set_state(bms, BMS_POWERON_STATE);
	}

	idle_check(bms);
	fault_check(bms);
	runtime(bms);
	canid_check(bms);
}

static void bms_fault_entry(void *obj)
{
	struct bms_t *bms = (struct bms_t *)obj;

	LOG_DBG("%s", __func__);

	led_display_soc(0);
	bms->sm_fault_code_anim = bms->sm_fault_code;
	bms->sm_fault_code_anim_tick = 0;
	bms->sm_fault_runtime = 0;
	bms_set_frequency(bms, 10);
	if (bms->sm_fault_code == f_utc || bms->sm_fault_code == f_otc) {
		if (bms->can_id == CANID_RIGHT || bms->can_id == CANID_LEFT) {
			bms_chgmos_opt(bms->dev, true);
		} else {
			bms_chgmos_opt(bms->dev, false);
		}
		bms_dsgmos_opt(bms->dev, true);
	} else if (bms->sm_fault_code == f_utd || bms->sm_fault_code == f_otd) {
		bms_chgmos_opt(bms->dev, false);
		bms_dsgmos_opt(bms->dev, false);
	} else {
		bms_chgmos_opt(bms->dev, false);
		bms_dsgmos_opt(bms->dev, false);
	}
}

static void bms_fault_run(void *obj)
{
	struct bms_t *bms = (struct bms_t *)obj;

	if (bms->sm_fault_code_anim == 0) {
		if (bms->sm_fault_code_anim_tick++ > 20) {
			bms->sm_fault_runtime++;
			bms->sm_fault_code_anim = bms->sm_fault_code;
			bms->sm_fault_code_anim_tick = 0;
			led_display_soc(0);
		}
	} else {
		if (bms->sm_fault_code_anim) {
			if (bms->sm_fault_code_anim_tick == 1) {
				led_set_state(3, true);
			} else if (bms->sm_fault_code_anim_tick == 5) {
				led_set_state(3, false);
			} else if (bms->sm_fault_code_anim_tick == 9) {
				bms->sm_fault_code_anim--;
				bms->sm_fault_code_anim_tick = 0;
			}
			bms->sm_fault_code_anim_tick++;
		} else {
			bms->sm_fault_code_anim_tick = 0;
		}
	}
	led_set_toggle(0);
	led_set_toggle(1);
	// led_set_toggle(2);
	idle_check(bms);
	fault_check(bms);
	runtime(bms);
	canid_check(bms);
}

static void bms_flash_entry(void *obj)
{
	struct bms_t *bms = (struct bms_t *)obj;

	LOG_DBG("%s", __func__);

	bms_set_frequency(bms, 5);
}

static void bms_flash_run(void *obj)
{
	struct bms_t *bms = (struct bms_t *)obj;
	static int soc = 0, tick = 0;

	if (bms->can_id == CANID_CHARGER) {
		bms_set_state(bms, BMS_POWERON_STATE);
	}

	if (bms->sm_flash_click) {
		tick = 0;
		soc = 100;
		// led_display_soc(soc);
	} else {
		tick += MAX_FREQUENCY / bms->sm_frequency;
		if (tick++ >= MAX_FREQUENCY * 3) {
			tick = 0;
			soc = 0;
			fault_check(bms);
			bms_set_state(bms, BMS_POWERON_STATE);
		} else {

			led_display_soc(soc);

			soc = soc == 0 ? 100 : 0;
		}
	}

	idle_check(bms);
	runtime(bms);
	canid_check(bms);
}
static void bms_shutdown_entry(void *obj)
{
	struct bms_t *bms = (struct bms_t *)obj;

	LOG_DBG("%s", __func__);
	bms_set_frequency(bms, 100);
}
static void bms_shutdown_run(void *obj)
{
	struct bms_t *bms = (struct bms_t *)obj;
	static int shutdown_tick = 100;

	led_display_soc(shutdown_tick);
	if (shutdown_tick == 10) {
		bms_chgmos_opt(bms->dev, false);
		bms_dsgmos_opt(bms->dev, false);
	} else if (shutdown_tick == 0) {
		if (bms->sm_no_save == false)
			strore_bms_info_write(bms);
	} else if (shutdown_tick == -10) // delay 100ms to shutdown
	{
		power_switch(false);
	}
	shutdown_tick--;
}

static const struct smf_state bms_states[] = {
	[BMS_INIT_STATE] = SMF_CREATE_STATE(bms_init_entry, bms_init_run, bms_init_exit),
	[BMS_POWERON_ANIM_STATE] =
		SMF_CREATE_STATE(bms_poweron_anim_entry, bms_poweron_anim_run, NULL),
	[BMS_POWERON_STATE] = SMF_CREATE_STATE(bms_poweron_entry, bms_poweron_run, NULL),
	[BMS_CHARGING_STATE] = SMF_CREATE_STATE(bms_charging_entry, bms_charging_run, NULL),
	[BMS_FAULT_STATE] = SMF_CREATE_STATE(bms_fault_entry, bms_fault_run, NULL),
	[BMS_FLASH_STATE] = SMF_CREATE_STATE(bms_flash_entry, bms_flash_run, NULL),
	[BMS_SHUTDOWN_STATE] = SMF_CREATE_STATE(bms_shutdown_entry, bms_shutdown_run, NULL),
};

BUILD_ASSERT(ARRAY_SIZE(bms_states) == BMS_STATE_COUNT);

void bms_set_state(const struct bms_t *bms, const enum bms_state_t state)
{
	__ASSERT(state < ARRAY_SIZE(bms_states), "invalid bms_state %d", state);
	smf_set_state(SMF_CTX(bms), &bms_states[state]);
}

enum bms_state_t bms_get_state(struct bms_t *bms)
{
	return bms->ctx.current - &bms_states[0];
}

static void bms_timer_callback(struct k_timer *timer_id)
{
	void *data = k_timer_user_data_get(timer_id);
	struct bms_work_t *bms_work = (struct bms_work_t *)data;

	k_work_submit_to_queue(&bms_work_q, &bms_work->work);
}

static void bms_handler(struct k_work *work)
{
	struct bms_work_t *p = CONTAINER_OF(work, struct bms_work_t, work);
	struct bms_t *bms = p->bms;

	smf_run_state(SMF_CTX(bms));
	bms->sm_cycle_count += 1;
}

void bms_sm_init(struct bms_t *bms, const enum bms_state_t state)
{
	LOG_DBG("%s", __func__);
	bms_work.bms = bms;
	const struct k_work_queue_config bms_workq_cfg = {
		.name = "bmsworkq",
		.no_yield = true,
	};
	k_work_queue_init(&bms_work_q);

	k_work_queue_start(&bms_work_q, bms_stack_area, K_THREAD_STACK_SIZEOF(bms_stack_area), 0,
			   &bms_workq_cfg);

	k_work_init(&bms_work.work, bms_handler);

	k_timer_init(&bms->sm_timer, &bms_timer_callback, NULL);

	k_timer_user_data_set(&bms->sm_timer, (void *)&bms_work);

	bms_set_frequency(bms, 1);

	smf_set_initial(SMF_CTX(bms), &bms_states[state]);
}
