#include "store.h"

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/storage/flash_map.h>

#include <battery_manager_system/drivers/afe/afe.h>

#define LOG_LEVEL CONFIG_BMS_DDT_LOG_LEVEL
#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(store);

#define BMS_INFO_AREA FIXED_PARTITION_ID(bms_info_partition)

static void strore_bms_info_init(struct afe_last_info *bms_info)
{
	memset((void *)bms_info, 0, sizeof(struct afe_last_info));
	bms_info->magic = AFE_LAST_INFO_MAGIC;
}

void strore_bms_info_read(struct bms_t *bms)
{
	struct afe_ddt_data *afe_data = (struct afe_ddt_data *)bms->dev->data;
	struct afe_last_info *bms_info = &afe_data->last_info;
	const struct flash_area *fap;
	struct flash_sector bms_info_sector;
	int sec_cnt = 1;
	k_sem_take(&afe_data->info_lock, K_FOREVER);

	memset((void *)bms_info, 0, sizeof(struct afe_last_info));

	flash_area_open(BMS_INFO_AREA, &fap);

	flash_area_get_sectors(BMS_INFO_AREA, &sec_cnt, &bms_info_sector);

	for (int i = 0; i < bms_info_sector.fs_size; i += sizeof(struct afe_last_info)) {
		flash_area_read(fap, i, bms_info, sizeof(struct afe_last_info));
		if (bms_info->magic == AFE_LAST_INFO_MAGIC) {
			goto exit;
		} else if (bms_info->magic != 0xFFFFFFFF) {
			// TODO: bms info is importent, must handle old data when structrue is
			// modified .by zhengweiming
			strore_bms_info_init(bms_info);
			goto exit;
		}
	}

	if (bms_info->magic == 0xFFFFFFFF) { // no found record
		strore_bms_info_init(bms_info);
	}

exit:
	k_sem_give(&afe_data->info_lock);
	LOG_INF("voltage:%d Temperature1:%d Temperature2:%d Temperature3:%d E2ulFCC:%d RC:%d "
		"RSOC:%d "
		"E2uiCycleCount:%d cc:%d dc:%d cell_diff_max:%d poweronCount:%d runtime:%d ",
		bms_info->voltage, bms_info->Temperature1, bms_info->Temperature2,
		bms_info->Temperature3, bms_info->E2ulFCC, bms_info->RC, bms_info->RSOC,
		bms_info->E2uiCycleCount, bms_info->charge_coulomb, bms_info->discharge_coulomb,
		bms_info->cell_diff_max, bms_info->poweronCount + 1, bms_info->runtime);
	bms_info->runtime = 0;
	flash_area_close(fap);
}

static int strore_bms_info_flash_free_count(void)
{
	const struct flash_area *fap;
	struct flash_sector bms_info_sector;
	struct afe_last_info bms_info;
	int sec_cnt = 1;
	int i;

	flash_area_open(BMS_INFO_AREA, &fap);

	flash_area_get_sectors(BMS_INFO_AREA, &sec_cnt, &bms_info_sector);

	for (i = 0; i < bms_info_sector.fs_size; i += sizeof(struct afe_last_info)) {
		flash_area_read(fap, i, &bms_info, sizeof(struct afe_last_info));
		if (bms_info.magic == AFE_LAST_INFO_MAGIC) {
			break;
		} else if (bms_info.magic != 0xFFFFFFFF) {
			return 0; // data err
		}
	}
	flash_area_close(fap);

	return i / sizeof(struct afe_last_info);
}

void strore_bms_info_write(struct bms_t *bms)
{
	struct afe_ddt_data *afe_data = (struct afe_ddt_data *)bms->dev->data;
	struct afe_last_info *bms_info = &afe_data->last_info;
	const struct flash_area *fap;
	struct flash_sector bms_info_sector;
	int sec_cnt = 1;
	int free_cnt = strore_bms_info_flash_free_count();
	int rst = 0, retry = 3;

	if (bms_info->magic != AFE_LAST_INFO_MAGIC)
		return;

	flash_area_open(BMS_INFO_AREA, &fap);

	flash_area_get_sectors(BMS_INFO_AREA, &sec_cnt, &bms_info_sector);

	if (free_cnt == 0) {
		flash_area_erase(fap, 0, bms_info_sector.fs_size);
		free_cnt = strore_bms_info_flash_free_count();
	}

	do {
		rst = flash_area_write(fap, (free_cnt - 1) * sizeof(struct afe_last_info), bms_info,
				       sizeof(struct afe_last_info));
		retry--;
	} while (rst != 0 && retry > 0);

	flash_area_close(fap);
}