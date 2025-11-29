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
struct afe_ddt_data * afedata;

void bms_update(const struct device * dev)
{
  struct afe_ddt_data * data = (struct afe_ddt_data *)m_bms.dev->data;

  int len = offsetof(struct afe_sys_info, coulomb_count_mAs) - offsetof(struct afe_sys_info, cell_vol);

  make_pack_to_send(&m_bms, CMD_INFO_SEND, len, (uint8_t *)&data->info);
  make_pack_to_send(&m_bms, CMD_AFE_SEND, sizeof(data->raw), (uint8_t *)&data->raw);
}

void main(void)
{
  LOG_INF(">> [IDLE LOG] <<");
  uint32_t ready_tick = 0;
  int normal_run_tick = 0;

  m_bms.dev = bms_dev;
  afedata = (struct afe_ddt_data *)m_bms.dev->data;
  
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

    if(data->info.voltage < 40000) {
      led_set_toggle(4);
    }else if(data->info.voltage >= 40000){
      led_set_state(4,true);
    }

    k_sleep(K_MSEC(100));
  }

}
