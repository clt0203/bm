#pragma once

#include "state.h"
#define BOARD_ID      (0b101000 << 3)
#define CANID_UNKNOWM (0b101111 << 3)
#define CANID_RIGHT   BOARD_ID + 1
#define CANID_LEFT    BOARD_ID + 2
#define CANID_CHARGER BOARD_ID + 6
#define CANID_FACTORY BOARD_ID + 7

enum {
	CMD_ID = 0x00, // 读ID（软件ID和MCU ID）
	CMD_INFO_SEND,
	CMD_AFE_SEND,

	CMD_DCHG_MOS = 0x03, // 放电mos控制
	CMD_VOL_CALIBRATE,   // 电压校准
	CMD_0_CUR_CALIBRATE, // 0电流校准
	CMD_CUR_CALIBRATE,   // 电流校准
	CMD_TMP_CALIBRATE,   // 温度校准
	CMD_FLAG_CALIBRATE,  // 校准完成标志位
	CMD_CHG_MOS,	     // 充电mos控制
	CMD_POWER_HOLD,	     // 保持上电
	CMD_POWER_OFF,	     // 关机

	CMD_RECOVERY = 0x58,
	CMD_UPGRADE_REQUST,
	CMD_UPGRADE_INFO,
	CMD_FW_BLOCK_RECV,
	CMD_FW_CHECKSUM,
	CMD_FW_UPGRADE,

	CMD_BOOT_UPGRADE_REQUST = 0x69,
	CMD_BOOT_UPGRADE_INFO,
	CMD_BOOT_FW_BLOCK_RECV,
	CMD_BOOT_FW_CHECKSUM,
	CMD_BOOT_FW_UPGRADE,

	CMD_SELF_TEST = 0xF0,
	CMD_LED_TEST,
	CMD_KEY_TEST,
	CMD_FACTORY_MODE,
	CMD_STATION_READ,
	CMD_STATION_WRITE,
};

void can_init(struct bms_t *bms);
void make_pack_to_send(struct bms_t *bms, uint8_t cmd, uint16_t len, uint8_t *data);
