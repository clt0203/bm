/*
 * Copyright (c) 2012-2014 Wind River Systems, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "can.h"
#include "key.h"
#include "led.h"
#include "state.h"
#include "store.h"

#include <stdio.h>

#include <zephyr/device.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/kernel.h>

#include <battery_manager_system/ddt_bms.h>
#include <battery_manager_system/drivers/battery/battery.h>
#include <battery_manager_system/drivers/core/algorithms.h>

#define LOG_LEVEL CONFIG_BMS_DDT_LOG_LEVEL
#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(main);

#include "boot.h"
#include "wdt.h"

static struct bms_t m_bms;
const struct device *bms_dev = DEVICE_DT_GET(DT_ALIAS(ddt_afe));

// void data_print(const struct device *dev)
// {
// 	struct afe_ddt_data *afe_data = dev->data;
// 	static char str[512];
// 	snprintf(str, sizeof(str),
// 		 "info [cell(%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d)] v:%d c:%d "
// 		 "t(%d,%d,%d %d) fcc:%d rc:%d, rsoc:%d, cc:%d pack_conf(c:%d d:%d) "
// 		 "pack_status(dfet:%d cfet:%d pfet:%d l0v:%d d:%d c:%d, fc:%d fd:%d vdq:%d cal:%d "
// 		 "err:%d) "
// 		 "bat_statue(hv:%d lv:%d ocd1:%d ocd2:%d occ:%d sc:%d pf:%d utc:%d otc:%d utd:%d "
// 		 "otd:%d) bal:%04x res:%d",
// 		 afe_data->info.VCell[0], afe_data->info.VCell[1], afe_data->info.VCell[2],
// 		 afe_data->info.VCell[3], afe_data->info.VCell[4], afe_data->info.VCell[5],
// 		 afe_data->info.VCell[6], afe_data->info.VCell[7], afe_data->info.VCell[8],
// 		 afe_data->info.VCell[9], afe_data->info.VCell[10], afe_data->info.VCell[11],
// 		 afe_data->info.VCell[12], afe_data->info.VCell[13], afe_data->info.VCell[14],
// 		 afe_data->info.VCell[15], afe_data->info.Voltage, afe_data->info.CurCadc,
// 		 afe_data->info.Temperature1, afe_data->info.Temperature2,
// 		 afe_data->info.Temperature3, 1, afe_data->info.E2ulFCC, afe_data->info.RC,
// 		 afe_data->info.RSOC, afe_data->info.E2uiCycleCount,
// 		 afe_data->info.uiPackConfig.bits.bCHGEnd, afe_data->info.uiPackConfig.bits.bDSGEnd,
// 		 afe_data->info.uiPackStatus.bits.bDSG_FET,
// 		 afe_data->info.uiPackStatus.bits.bCHG_FET,
// 		 afe_data->info.uiPackStatus.bits.bPCHG_FET, afe_data->info.uiPackStatus.bits.bL0V,
// 		 afe_data->info.uiPackStatus.bits.bDSGING, afe_data->info.uiPackStatus.bits.bCHGING,
// 		 afe_data->info.uiPackStatus.bits.bFC, afe_data->info.uiPackStatus.bits.bFD,
// 		 afe_data->info.uiPackStatus.bits.bVDQ, afe_data->info.uiPackStatus.bits.bCAL,
// 		 afe_data->info.uiPackStatus.bits.bAFE_ERR, afe_data->info.uiBatStatus.bits.bHV,
// 		 afe_data->info.uiBatStatus.bits.bLV, afe_data->info.uiBatStatus.bits.bOCD1,
// 		 afe_data->info.uiBatStatus.bits.bOCD2, afe_data->info.uiBatStatus.bits.bOCC,
// 		 afe_data->info.uiBatStatus.bits.bSC, afe_data->info.uiBatStatus.bits.bPF,
// 		 afe_data->info.uiBatStatus.bits.bUTC, afe_data->info.uiBatStatus.bits.bOTC,
// 		 afe_data->info.uiBatStatus.bits.bUTD, afe_data->info.uiBatStatus.bits.bOTD,
// 		 afe_data->info.Balance, afe_data->info.batIDRes);
// 	LOG_DBG("%s", str);

// 	snprintf(str, sizeof(str),
// 		 "afe-raw [temp:%d,%d,%d cur:%d "
// 		 "cell(%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d) "
// 		 "cadc:%d]",
// 		 afe_data->raw.Temp1, afe_data->raw.Temp2, afe_data->raw.Temp3, afe_data->raw.Cur1,
// 		 afe_data->raw.Cell[0], afe_data->raw.Cell[1], afe_data->raw.Cell[2],
// 		 afe_data->raw.Cell[3], afe_data->raw.Cell[4], afe_data->raw.Cell[5],
// 		 afe_data->raw.Cell[6], afe_data->raw.Cell[7], afe_data->raw.Cell[8],
// 		 afe_data->raw.Cell[9], afe_data->raw.Cell[10], afe_data->raw.Cell[11],
// 		 afe_data->raw.Cell[12], afe_data->raw.Cell[13], afe_data->raw.Cell[14],
// 		 afe_data->raw.Cell[15], afe_data->raw.Cadc);
// 	LOG_DBG("%s\r", str);
// }

void bms_update(const struct device *dev)
{
	struct afe_ddt_data *afe_data = (struct afe_ddt_data *)m_bms.dev->data;

	make_pack_to_send(&m_bms, CMD_INFO_SEND, sizeof(afe_data->info),
			  (uint8_t *)&afe_data->info);
	make_pack_to_send(&m_bms, CMD_AFE_SEND, sizeof(afe_data->raw), (uint8_t *)&afe_data->raw);
	// data_print(dev);
}

void main(void)
{
	uint32_t ready_tick = 0;
	int normal_run_tick = 0;
	struct afe_ddt_data *afe_data = (struct afe_ddt_data *)m_bms.dev->data;

	wdt_init();
	m_bms.dev = bms_dev;

	hwinfo_get_device_id((uint8_t *)&m_bms.uuid, sizeof(m_bms.uuid));
	strore_init(&m_bms);
	bms_algo_init(m_bms.dev);

	led_display_soc(afe_data->info.RSOC);
	LOG_INF("uuid:%08x-%08x-%08x", m_bms.uuid[0], m_bms.uuid[1], m_bms.uuid[2]);

	bms_sm_init(&m_bms, BMS_INIT_STATE);
	can_init(&m_bms);
	led_init(&m_bms);
	key_init(&m_bms);

	while (1) {
		if (bms_is_ready(bms_dev) == true)
			break;
		if (ready_tick++ == 1000) {
			struct afe_sys_info *bms_info = &afe_data->info;
			bms_info->uiPackStatus.bits.bAFE_ERR = 1;
			LOG_ERR("bms is not ready");
			break;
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
			if (normal_run_tick < 30)
				normal_run_tick++;
		}
		task_wdt_feed(task_wdt_id);
		k_sleep(K_MSEC(100));
	}
}
