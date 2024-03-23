
#include "can.h"
#include "ring.h"
#include "state.h"
#include "store.h"

#include <zephyr/device.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/can.h>

#include <battery_manager_system/ddt_bms.h>
#include <battery_manager_system/drivers/afe/afe.h>
#include <battery_manager_system/dts/ddt_bms_define.h>

#define LOG_LEVEL CONFIG_BMS_DDT_LOG_LEVEL
#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(can);

#include "boot.h"

CAN_MSGQ_DEFINE(can_msgq, 5);

#if CONFIG_DDTBOOT_NOINIT_RAM_SIZE == 0
#error "undefine DDTBOOT_NOINIT_RAM_SIZE!"
#endif
uint32_t enteryRecovery[4]
	__attribute__((section(".ddtboot_noinit"))); // 0:init flag, 1:app set flag,
						     // 2:recovery flag, 3:reserved

#define PACK_NULL 0x00 // 不分包
#define PACK_BEG  0x01 // 分包第一个
#define PACK_MID  0x02 // 分包中间的包
#define PACK_END  0x03 // 分包末尾

#define bits_r(val, n, bits_m)	  (((val) & ((bits_m) << (n))) >> (n))
#define bits_w(val, n, bits_m, w) (((val) & ~((bits_m) << (n))) | (((w) & (bits_m)) << (n)))

#define packflag_r(ext)	   bits_r(ext, 27, 0x3)
#define packflag_w(ext, v) bits_w(ext, 27, 0x3, v)

#define packn_r(ext)	bits_r(ext, 19, 0xff)
#define packn_w(ext, v) bits_w(ext, 19, 0xff, v)

#define canid_r(ext)	bits_r(ext, 0, 0x1ff)
#define canid_w(ext, v) bits_w(ext, 0, 0x1ff, v)

#define cmd_r(ext)    bits_r(ext, 9, 0x3ff)
#define cmd_w(ext, v) bits_w(ext, 9, 0x3ff, v)

#define PACK_N_BUFS 64

#define RX_THREAD_PRIORITY   2
#define RX_THREAD_STACK_SIZE 512

K_THREAD_STACK_DEFINE(rx_thread_stack, RX_THREAD_STACK_SIZE);
K_THREAD_STACK_DEFINE(tx_thread_stack, RX_THREAD_STACK_SIZE);
struct k_thread rx_thread_data;
struct k_thread tx_thread_data;

K_THREAD_STACK_DEFINE(canid_update_thread_stack, RX_THREAD_STACK_SIZE);
struct k_thread canid_update_thread_data;

const struct device *const can_dev = DEVICE_DT_GET(DT_CHOSEN(zephyr_can));
static const struct adc_dt_spec canid_adc_dt = ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), 1);
static uint16_t canid_adc_raw;
static struct adc_sequence canid_adc_sequence = {
	.buffer = &canid_adc_raw,
	/* buffer size in bytes, not number of samples */
	.buffer_size = sizeof(canid_adc_raw),
};

typedef struct {
	unsigned short
		PackGauss; // 分包计数累加和(防止中间丢包:收到报尾，根据报尾的数值，计算该数列求和，若正确则与PackCnt相同)
	unsigned short Id; // 发送方ID
	unsigned short Cmd;		 // 指令
	unsigned char Error;		 // 错误标志
	unsigned int Len;		 // 数据的长度
	unsigned char Buff[PACK_N_BUFS]; // 临时数据区(根据实际需要设定)
} S_CAN_N;
S_CAN_N CanPackN;

int make_pack_to_send(struct bms_t *bms, uint8_t cmd, uint16_t len, uint8_t *data)
{
	uint8_t seg = 0;
	uint8_t lenTemp = len;
	struct can_frame frame = {0};
	int canid = bms->can_id;
	int rst = 0, retry;

	frame.flags = CAN_FRAME_IDE;
	do {
		frame.id = canid_w(0, canid);
		frame.id = cmd_w(frame.id, cmd);
		if (0 == seg) { // 单包
			if (len <= 8) {
				frame.id = packflag_w(frame.id, 0);
				frame.id = packn_w(frame.id, seg);
				memcpy(frame.data, data, len);
				frame.dlc = len;
			} else { // 多包第一包
				frame.id = packflag_w(frame.id, 1);
				frame.id = packn_w(frame.id, seg++);
				memcpy(frame.data, data, 8);
				frame.dlc = 8;
			}
		} else if (lenTemp <= 8) { // 多包最后一包
			frame.id = packflag_w(frame.id, 3);
			frame.id = packn_w(frame.id, seg++);
			memcpy(frame.data, data, lenTemp);
			frame.dlc = lenTemp;
		} else { // 多包中间包
			frame.id = packflag_w(frame.id, 2);
			frame.id = packn_w(frame.id, seg++);
			memcpy(frame.data, data, 8);
			frame.dlc = 8;
		}
		if (lenTemp > 8) {
			data += 8;
			lenTemp -= 8;
		} else
			lenTemp = 0;
		// LOG_DBG("cmd:%x,canid:%x,packn:%d,packflag:%d\r\n", cmd_r(frame.id),
		// 	canid_r(frame.id), packn_r(frame.id), packflag_r(frame.id));
		rst = ring_write(&bms->can_tx_rb, &frame);
		if (rst != 0) {
			retry = 3;
			do {
				k_sleep(K_MSEC(1));
				ring_write(&bms->can_tx_rb, &frame);
			} while (retry--);
		};
	} while (lenTemp);
	return 0;
}

static void deal_can_rx_msg(struct bms_t *bms, unsigned short canid, unsigned short cmd, int len,
			    unsigned char *data)
{
#ifdef CONFIG_DEBUG
	LOG_DBG("cmd:0x%02x len:%d ", cmd, len);
#endif
	switch (cmd) {
	// case CMD_ID:
	// 	struct boot_arg arg;
	// 	struct _id id;
	// 	boot_arg_get(&arg);
	// 	id.sw_version = arg.app_version;
	// 	hwinfo_get_device_id(id.mcu_id, sizeof(id.mcu_id));
	// 	make_pack_to_send(0x140, CMD_ID, sizeof(struct _id), &id);
	// 	break;
	case CMD_SOC_RESET: {
		bms_soc_reset(bms->dev);
		break;
	}
	case CMD_DCHG_MOS: {
		if (len != 1) {
			return;
		}
		bms_dsgmos_opt(bms->dev, data[0] == 1 ? true : false);
		LOG_DBG("dchg:%d", data[0] == 1 ? true : false);
		make_pack_to_send(bms, CMD_DCHG_MOS, 1, data);
		break;
	}
	case CMD_CHG_MOS: {
		if (len != 1) {
			return;
		}
		bms_chgmos_opt(bms->dev, data[0] == 1 ? true : false);
		LOG_DBG("chg:%d", data[0] == 1 ? true : false);
		make_pack_to_send(bms, CMD_CHG_MOS, 1, data);
		break;
	}
	case CMD_FLAG_CALIBRATE: {
		struct afe_ddt_data *afe_data = (struct afe_ddt_data *)bms->dev->data;
		struct afe_sys_info *bms_info = &afe_data->info;
		struct afe_calibrate *bms_cali = &afe_data->cali;
		bms_cali->calibrated = 0xaa;
		bms_info->pack_stat.bits.cali = 1;
		strore_bms_factory_write(bms);
		make_pack_to_send(bms, CMD_FLAG_CALIBRATE, 1, data);
		break;
	}
	case CMD_VOL_CALIBRATE: {
		struct afe_ddt_data *afe_data = (struct afe_ddt_data *)bms->dev->data;
		struct afe_calibrate *bms_cali = &afe_data->cali;
		memcpy(&bms_cali->vol_pack_gain, data, sizeof(bms_cali->vol_pack_gain));
		make_pack_to_send(bms, CMD_VOL_CALIBRATE, sizeof(bms_cali->vol_pack_gain),
				  (uint8_t *)&bms_cali->vol_pack_gain);
		break;
	}
	case CMD_0_CUR_CALIBRATE: {
		struct afe_ddt_data *afe_data = (struct afe_ddt_data *)bms->dev->data;
		struct afe_calibrate *bms_cali = &afe_data->cali;
		memcpy(&bms_cali->cadc_zero, data, sizeof(bms_cali->cadc_zero));
		make_pack_to_send(bms, CMD_0_CUR_CALIBRATE, sizeof(bms_cali->cadc_zero),
				  (uint8_t *)&bms_cali->cadc_zero);
		break;
	}
	case CMD_CUR_CALIBRATE: {
		struct afe_ddt_data *afe_data = (struct afe_ddt_data *)bms->dev->data;
		struct afe_calibrate *bms_cali = &afe_data->cali;
		memcpy(&bms_cali->cadc_gain, data, sizeof(bms_cali->cadc_gain));
		make_pack_to_send(bms, CMD_0_CUR_CALIBRATE, sizeof(bms_cali->cadc_gain),
				  (uint8_t *)&bms_cali->cadc_gain);
		break;
	}
	case CMD_TMP_CALIBRATE: {
		struct afe_ddt_data *afe_data = (struct afe_ddt_data *)bms->dev->data;
		struct afe_calibrate *bms_cali = &afe_data->cali;
		struct afe_sys_info *bms_info = &afe_data->info;
		int extTemp;
		memcpy(&extTemp, data, len);
		memcpy(&bms_cali->cadc_gain, data, sizeof(bms_cali->cadc_gain));
		bms_cali->temp1_offs = extTemp - bms_info->temperature1;
		bms_cali->temp2_offs = extTemp - bms_info->temperature2;
		bms_cali->temp3_offs = extTemp - bms_info->temperature3;
		make_pack_to_send(bms, CMD_TMP_CALIBRATE, len, data);
		break;
	}
	case CMD_POWER_HOLD: {
		bms_set_state(bms, BMS_POWERON_ANIM_STATE);
		make_pack_to_send(bms, cmd, len, data);
		break;
	}
	case CMD_POWER_OFF: {
		bms_set_state(bms, BMS_SHUTDOWN_STATE);
		make_pack_to_send(bms, cmd, len, data);
		break;
	}
	case CMD_RECOVERY: {
		enteryRecovery[1] = 1;
		enteryRecovery[2] = BOOT_ARG_FLAG_RECOVERY;
		strore_bms_info_write(bms);
		jump_to_boot();
		break;
	}
	case CMD_STORE_READ_ALL: {
		struct afe_last_info info;
		int count = strore_bms_info_get_count(bms);
		int len = offsetof(struct afe_last_info, unuse) -
			  offsetof(struct afe_last_info, voltage);
		for (int i = 0; i < count; i++) {
			if (strore_bms_info_read_by_idx(bms, i, &info) == true) {
				make_pack_to_send(bms, cmd, len, (uint8_t *)&info.voltage);
				k_sleep(K_MSEC(1));
			}
		}
		make_pack_to_send(bms, CMD_STORE_READ_END, 0, 0);
		break;
	}
	case CMS_SYNC_TIMESTAMP: {
		if (len != 4) {
			return;
		}
		memcpy(&bms->sync_timestamp, data, len);
		make_pack_to_send(bms, cmd, len, data);
		break;
	}
	case CMS_AFE_CFG_GET:{
		uint8_t data[26];
		bms_afe_cfg_get(bms->dev, data, sizeof(data));
		make_pack_to_send(bms, CMS_AFE_CFG_GET, sizeof(data), data);
		break;
	}
	default: {
		data[0] = -1;
		make_pack_to_send(bms, cmd, 1, data);
		break;
	}
	}
}

static void package_can_rx_msg(struct bms_t *bms, struct can_frame *p_can_msg)
{
	int eid = p_can_msg->id;
	int packflag = packflag_r(eid);
	int packn = packn_r(eid);
	int canid = canid_r(eid);
	int cmd = cmd_r(eid);
	int dlc = p_can_msg->dlc;
	int i;

	if (PACK_BEG == packflag) // 分包第一个
	{
		CanPackN.Cmd =
			cmd; // 初始化分包缓存(当一个分包发送中途发生意外，下次分包的头可以清除原数据)
		CanPackN.Error = false;
		CanPackN.Len = 0;
		CanPackN.PackGauss = 0;
		CanPackN.Id = canid;
	} else if (PACK_END == packflag) // 分包最后一个，检验包的完整性
	{
		CanPackN.PackGauss += packn;
		if (CanPackN.PackGauss != (((1 + packn) * packn) / 2)) {
			CanPackN.Cmd = 0;
			CanPackN.Error = 1;
		}
	} else {
		CanPackN.PackGauss += packn;
	}

	if (CanPackN.Cmd != cmd) {
		CanPackN.Error = true;
	} // 检查是否同一指令,同一接收地址的分包段

	if ((CanPackN.Len + dlc) > PACK_N_BUFS) {
		printk("len > PACK_N_BUFS");
		return;
	}

	for (i = 0; i < dlc; i++) // 从接收缓冲区拷贝数据到分包缓冲区
	{
		CanPackN.Buff[CanPackN.Len++] = p_can_msg->data[i];
	}

	// 最后一个包,并且没有发生错误,那么就将这组包拷贝进相应结构体
	if ((PACK_END == packflag) && (CanPackN.Error == false)) {
		deal_can_rx_msg(bms, canid, CanPackN.Cmd, CanPackN.Len, CanPackN.Buff);
	}
}

static void recv_can_msg(struct bms_t *bms, struct can_frame *p_can_msg)
{
	int eid = p_can_msg->id;
	int packflag = packflag_r(eid);
	int packn = packn_r(eid);
	int canid = canid_r(eid);
	int cmd = cmd_r(eid);
	int dlc = p_can_msg->dlc;

	(void)packn;

	if (packflag == PACK_NULL) { // 单包
		deal_can_rx_msg(bms, canid, cmd, dlc, p_can_msg->data);
	} else {
		package_can_rx_msg(bms, p_can_msg);
	}

	// LOG_DBG("efid:0x%x, packflag:%d, packn:%d, canid:0x%x, "
	// 	"cmd:0x%x, "
	// 	"dlc:%d",
	// 	eid, packflag, packn, canid, cmd, dlc);
}

static void send_thread(void *arg1, void *arg2, void *arg3)
{
	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);
	struct can_frame frame;
	struct bms_t *bms = (struct bms_t *)arg1;
	int rst;

	while (1) {
		do {
			rst = ring_read(&bms->can_tx_rb, &frame);
			if (rst == -1)
				break;
			can_send(can_dev, &frame, K_FOREVER, NULL, NULL);
		} while (1);

		k_sleep(K_MSEC(1));
	}
}

static void recv_thread(void *arg1, void *arg2, void *arg3)
{
	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);
	struct can_frame frame;
	struct bms_t *bms = (struct bms_t *)arg1;

	while (1) {
		if (k_msgq_get(&can_msgq, &frame, K_FOREVER) == 0) {
			recv_can_msg(bms, &frame);
		}
	}
}

static int32_t canid_adc_get(void)
{
	int err;
	int32_t val;
	err = adc_read(canid_adc_dt.dev, &canid_adc_sequence);
	if (err < 0) {
		LOG_ERR("Could not read (%d)\n", err);
		return -1;
	}
	val = canid_adc_raw;
	adc_raw_to_millivolts_dt(&canid_adc_dt, &val);
	if (err < 0) {
		LOG_ERR(" (value in mV not available)\n");
		return -1;
	}

	return 30000 * val / (3300 - val);
}

static void upate_filter(uint32_t canid)
{
	struct can_filter filter = {
		.flags = CAN_FILTER_DATA | CAN_FILTER_IDE, .id = canid, .mask = 0x1ff};
	static int filter_id = -1;
	static uint32_t canid_ = -1;
	if (canid == canid_)
		return;
	if (canid == -1)
		return;
	canid_ = canid;
	if (filter_id != -1) {
		can_remove_rx_filter(can_dev, filter_id);
	}
	filter_id = can_add_rx_filter_msgq(can_dev, &can_msgq, &filter);
}

static void canid_update_thread(void *arg1, void *arg2, void *arg3)
{
	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);
	struct bms_t *bms = (struct bms_t *)arg1;
	struct afe_ddt_data *data = (struct afe_ddt_data *)bms->dev->data;
	struct afe_sys_info *bms_info = &data->info;
#define ONLINE_VALID_TICK  10
#define OFFLINE_VALID_TICK 80
	int online_tick = 0;
	int offline_tick = 0;

	while (1) {
		bms_info->bat_id_res = canid_adc_get();

		if (BETWEEN(bms_info->bat_id_res, 0, 20000)) {
			if (online_tick++ > ONLINE_VALID_TICK)
				bms->can_id = CANID_LEFT;
			offline_tick = 0;
			upate_filter(bms->can_id);
		} else if (BETWEEN(bms_info->bat_id_res, 90000, 110000)) {
			if (online_tick++ > ONLINE_VALID_TICK)
				bms->can_id = CANID_RIGHT;
			offline_tick = 0;
			upate_filter(bms->can_id);
		} else if (BETWEEN(bms_info->bat_id_res, 20000, 40000)) {
			if (online_tick++ > ONLINE_VALID_TICK)
				bms->can_id = CANID_CHARGER;
			offline_tick = 0;
			upate_filter(bms->can_id);
		} else if (BETWEEN(bms_info->bat_id_res, 40000, 60000)) {
			if (online_tick++ > ONLINE_VALID_TICK)
				bms->can_id = CANID_FACTORY;
			offline_tick = 0;
			upate_filter(bms->can_id);
		} else {
			online_tick = 0;
			if (bms->sm_fault_code == 0) {
				if (offline_tick++ == OFFLINE_VALID_TICK) {
					bms_set_state(bms, BMS_SHUTDOWN_STATE);
				}
			} else {
				offline_tick = 0;
			}
			bms->can_id = CANID_UNKNOWM;
			upate_filter(bms->can_id);
		}
		k_sleep(K_MSEC(100));
	}
}

void can_init(struct bms_t *bms)
{
	struct afe_ddt_data *data = (struct afe_ddt_data *)bms->dev->data;
	struct afe_sys_info *bms_info = &data->info;
	int ret;
	k_tid_t rx_tid;

	bms_info->bat_id_res = CANID_UNKNOWM;
	bms->can_id = CANID_UNKNOWM;

	ret = adc_channel_setup_dt(&canid_adc_dt);
	if (ret < 0) {
		LOG_ERR("Could not setup channel #%d (%d)\n", canid_adc_dt.channel_id, ret);
		return;
	}
	(void)adc_sequence_init_dt(&canid_adc_dt, &canid_adc_sequence);

	if (!device_is_ready(can_dev)) {
		LOG_ERR("CAN: Device %s not ready.", can_dev->name);
		return;
	}
	ret = can_start(can_dev);
	if (ret != 0) {
		LOG_ERR("Error starting CAN controller [%d]", ret);
		return;
	}
	rx_tid = k_thread_create(&rx_thread_data, rx_thread_stack,
				 K_THREAD_STACK_SIZEOF(rx_thread_stack), recv_thread, bms, NULL,
				 NULL, RX_THREAD_PRIORITY, 0, K_NO_WAIT);
	if (!rx_tid) {
		LOG_ERR("ERROR spawning rx thread");
	}

	rx_tid = k_thread_create(&tx_thread_data, tx_thread_stack,
				 K_THREAD_STACK_SIZEOF(tx_thread_stack), send_thread, bms, NULL,
				 NULL, RX_THREAD_PRIORITY, 0, K_NO_WAIT);
	if (!rx_tid) {
		LOG_ERR("ERROR spawning rx thread");
	}

	rx_tid = k_thread_create(&canid_update_thread_data, canid_update_thread_stack,
				 K_THREAD_STACK_SIZEOF(canid_update_thread_stack),
				 canid_update_thread, bms, NULL, NULL, RX_THREAD_PRIORITY, 0,
				 K_MSEC(500));
	if (!rx_tid) {
		LOG_ERR("ERROR spawning rx thread");
	}
	ring_init(&bms->can_tx_rb, 30, sizeof(struct can_frame));
}
