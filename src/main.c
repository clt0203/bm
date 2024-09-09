/*
 * Copyright (c) 2012-2014 Wind River Systems, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <app_version.h>
#include <battery_manager_system/ddt_bms.h>
#include <battery_manager_system/drivers/battery/battery.h>
#include <battery_manager_system/drivers/core/algorithms.h>
#include <stdio.h>
#include <zephyr/device.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/kernel.h>

#include "can.h"
#include "key.h"
#include "led.h"
#include "state.h"
#include "store.h"

#define LOG_LEVEL CONFIG_BMS_DDT_LOG_LEVEL
#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(main);

#include "boot.h"
#include "wdt.h"

static struct bms_t m_bms;
const struct device * bms_dev = DEVICE_DT_GET(DT_ALIAS(ddt_afe));

// void data_print(const struct device *dev)
// {
// 	struct afe_ddt_data *data = dev->data;
// 	static char str[512];
// 	snprintf(str, sizeof(str),
// 		 "info [cell(%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d)] v:%d c:%d "
// 		 "t(%d,%d,%d %d) fcc:%d rc:%d, rsoc:%d, cc:%d pack_conf(c:%d d:%d) "
// 		 "pack_status(dfet:%d cfet:%d pfet:%d l0v:%d d:%d c:%d, fc:%d fd:%d vdq:%d cal:%d "
// 		 "err:%d) "
// 		 "bat_statue(hv:%d lv:%d ocd1:%d ocd2:%d occ:%d sc:%d pf:%d utc:%d otc:%d utd:%d "
// 		 "otd:%d) bal:%04x res:%d",
// 		 data->info.cell_vol[0], data->info.cell_vol[1], data->info.cell_vol[2],
// 		 data->info.cell_vol[3], data->info.cell_vol[4], data->info.cell_vol[5],
// 		 data->info.cell_vol[6], data->info.cell_vol[7], data->info.cell_vol[8],
// 		 data->info.cell_vol[9], data->info.cell_vol[10], data->info.cell_vol[11],
// 		 data->info.cell_vol[12], data->info.cell_vol[13], data->info.cell_vol[14],
// 		 data->info.cell_vol[15], data->info.voltage, data->info.current,
// 		 data->info.temperature1, data->info.temperature2,
// 		 data->info.temperature3, 1, data->info.full_charge_coulomb,
// data->info.remain_coulomb, 		 data->info.remain_soc, data->info.cycle_count,
// 		 data->info.pack_cfg.bits.chg_end, data->info.pack_cfg.bits.dsg_end,
// 		 data->info.pack_stat.bits.dsg_mos,
// 		 data->info.pack_stat.bits.chg_mos,
// 		 data->info.pack_stat.bits.pchg_mos,
// data->info.pack_stat.bits.low_vol_deny_chg,
// data->info.pack_stat.bits.dsging, data->info.pack_stat.bits.chging,
// data->info.pack_stat.bits.full_charge, data->info.pack_stat.bits.full_discharge,
// data->info.pack_stat.bits.full_charge_update, data->info.pack_stat.bits.cali,
// data->info.pack_stat.bits.afe_err, data->info.bat_stat.bits.high_vol,
// data->info.bat_stat.bits.low_vol, data->info.bat_stat.bits.dischg_over_cur1,
// data->info.bat_stat.bits.dischg_over_cur2, data->info.bat_stat.bits.chg_over_cur,
// data->info.bat_stat.bits.short_cur, data->info.bat_stat.bits.sec_protect,
// data->info.bat_stat.bits.charge_low_temp, data->info.bat_stat.bits.charge_over_temp,
// data->info.bat_stat.bits.discharge_low_temp, data->info.bat_stat.bits.discharge_over_temp,
// data->info.balance, data->info.bat_id_res); 	LOG_DBG("%s", str);

// 	snprintf(str, sizeof(str),
// 		 "afe-raw [temp:%d,%d,%d cur:%d "
// 		 "cell(%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d) "
// 		 "cadc:%d]",
// 		 data->raw.temp1, data->raw.temp2, data->raw.temp3, data->raw.cur,
// 		 data->raw.cell[0], data->raw.cell[1], data->raw.cell[2],
// 		 data->raw.cell[3], data->raw.cell[4], data->raw.cell[5],
// 		 data->raw.cell[6], data->raw.cell[7], data->raw.cell[8],
// 		 data->raw.cell[9], data->raw.cell[10], data->raw.cell[11],
// 		 data->raw.cell[12], data->raw.cell[13], data->raw.cell[14],
// 		 data->raw.cell[15], data->raw.cadc);
// 	LOG_DBG("%s\r", str);
// }

void bms_update(const struct device * dev)
{
  struct afe_ddt_data * data = (struct afe_ddt_data *)m_bms.dev->data;

  int len =
    offsetof(struct afe_sys_info, coulomb_count_mAs) - offsetof(struct afe_sys_info, cell_vol);

  make_pack_to_send(&m_bms, CMD_INFO_SEND, len, (uint8_t *)&data->info);
  make_pack_to_send(&m_bms, CMD_AFE_SEND, sizeof(data->raw), (uint8_t *)&data->raw);
  // data_print(dev);
}

void main(void)
{
  LOG_INF(">> [IDLE LOG] <<");
  uint32_t ready_tick = 0;
  int normal_run_tick = 0;
  m_bms.dev = bms_dev;
  struct afe_ddt_data * data = (struct afe_ddt_data *)m_bms.dev->data;

  data->info.app_version = APP_VERSION;
  data->info.build_timestamp = APP_BUILD_TIMESTAMP;

  wdt_init();

  hwinfo_get_device_id((uint8_t *)&m_bms.uuid, sizeof(m_bms.uuid));
  strore_init(&m_bms);
  bms_algo_init(m_bms.dev);

  led_display_soc(data->info.remain_soc);
  LOG_INF("uuid:%08x-%08x-%08x", m_bms.uuid[0], m_bms.uuid[1], m_bms.uuid[2]);

  bms_sm_init(&m_bms, BMS_INIT_STATE);
  can_init(&m_bms);
  led_init(&m_bms);
  key_init(&m_bms);

  // for fix some weird battery(PVT) which can not store flash
  // data->info.long_endurance_charge_voltage = 4162;
  // data->last_info.long_endurance_charge_voltage = 4162;

  // strore_bms_info_write(&m_bms);

  while (1) {
    if (bms_is_ready(bms_dev) == true) break;
    if (ready_tick++ == 1000) {
      struct afe_sys_info * bms_info = &data->info;
      bms_info->pack_stat.bits.afe_err = 1;
      LOG_ERR("bms is not ready");
      break;
    }
    if (ready_tick % 100 == 0) {
      task_wdt_feed(task_wdt_id);
    }
    k_sleep(K_MSEC(1));
  }

  bms_update_cb_reg(bms_dev, bms_update);

  while (1) {
    if (normal_run_tick == 10) {
      struct boot_arg arg;
      boot_arg_get(&arg);
      if (arg.app_boot_cnt == 0) {
        arg.app_boot_cnt = 1;
        boot_arg_save(&arg);
      }
    } else {
      if (normal_run_tick < 30) normal_run_tick++;
    }
    task_wdt_feed(task_wdt_id);
    k_sleep(K_MSEC(100));
  }
}
