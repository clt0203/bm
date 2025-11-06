#include "store.h"

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/storage/flash_map.h>

#define LOG_LEVEL CONFIG_BMS_DDT_LOG_LEVEL
#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(store);
extern int record_min_volt;
extern bool update_long_endurance_charge_voltage_flag;
#define BMS_INFO_AREA FIXED_PARTITION_ID(bms_info_partition)
#define BMS_INFO_BACKUP_AREA FIXED_PARTITION_ID(bms_info_backup_partition)
#define BMS_FACTORY_AREA FIXED_PARTITION_ID(factory_partition)

static void strore_bms_info_init(struct afe_last_info * bms_info)
{
  memset((void *)bms_info, 0, sizeof(struct afe_last_info));
  bms_info->magic = AFE_LAST_INFO_MAGIC;
}

static int strore_bms_info_flash_free_count(void)
{
  const struct flash_area * fap;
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
      return 0;  // data err
    }
  }
  flash_area_close(fap);

  return i / sizeof(struct afe_last_info);
}

bool strore_bms_info_read_by_idx(struct bms_t * bms, int idx, struct afe_last_info * info)
{
  const struct flash_area *fap, *backup_fap;
  struct flash_sector backup_sector;
  int sec_cnt = 1;
  int offset = idx * sizeof(struct afe_last_info);

  flash_area_open(BMS_INFO_BACKUP_AREA, &backup_fap);
  flash_area_open(BMS_INFO_AREA, &fap);
  flash_area_get_sectors(BMS_INFO_BACKUP_AREA, &sec_cnt, &backup_sector);
  if (offset >= backup_sector.fs_size) {
    flash_area_read(fap, offset - backup_sector.fs_size, info, sizeof(struct afe_last_info));
  } else {
    flash_area_read(backup_fap, offset, info, sizeof(struct afe_last_info));
  }
  flash_area_close(fap);
  flash_area_close(backup_fap);
  if (info->magic == AFE_LAST_INFO_MAGIC) return true;
  return false;
}

int strore_bms_info_get_count(struct bms_t * bms)
{
  return (2048 / sizeof(struct afe_last_info));  //  BMS_INFO_BACKUP_AREA+BMS_INFO_AREA
}

static void strore_bms_info_read(struct bms_t * bms)
{
  struct afe_ddt_data * data = (struct afe_ddt_data *)bms->dev->data;
  struct afe_last_info * bms_last_info = &data->last_info;
  const struct flash_area * fap;
  struct flash_sector bms_info_sector;
  int sec_cnt = 1;
  
  k_sem_take(&data->info_lock, K_FOREVER);

  memset((void *)bms_last_info, 0, sizeof(struct afe_last_info));

  flash_area_open(BMS_INFO_AREA, &fap);

  flash_area_get_sectors(BMS_INFO_AREA, &sec_cnt, &bms_info_sector);

  for (int i = 0; i < bms_info_sector.fs_size; i += sizeof(struct afe_last_info)) {

    flash_area_read(fap, i, bms_last_info, sizeof(struct afe_last_info));
    
    if (bms_last_info->magic == AFE_LAST_INFO_MAGIC) {
    
      goto exit;
    
    } else if (bms_last_info->magic != 0xFFFFFFFF) {
    
      strore_bms_info_init(bms_last_info);
      goto exit;
    
    }
  }

  if (bms_last_info->magic == 0xFFFFFFFF) {  // no found record
    strore_bms_info_init(bms_last_info);
  }

exit:
  k_sem_give(&data->info_lock);
  LOG_INF(
    "voltage:%d temperature1:%d temperature2:%d temperature3:%d full_charge_coulomb:%d "
    "RC:%d "
    "remain_soc:%d "
    "cycle_count:%d cc:%d dc:%d cell_diff_max:%d poweronCount:%d runtime:%d bat_s:%d"
    " cc_mAs:%d soc_delta:%f full_d:%d full_c%d poweroff_ts:%d long_endurance_charge_voltage:%d "
    "flash_free:%d",
    bms_last_info->voltage, bms_last_info->temperature1, bms_last_info->temperature2,
    bms_last_info->temperature3, bms_last_info->full_charge_coulomb, bms_last_info->remain_coulomb,
    bms_last_info->remain_soc, bms_last_info->cycle_count, bms_last_info->charge_coulomb,
    bms_last_info->discharge_coulomb, bms_last_info->cell_diff_max, bms_last_info->poweronCount + 1,
    bms_last_info->runtime, bms_last_info->bat_stat.val, bms_last_info->coulomb_count_mAs,
    bms_last_info->soc_delta, bms_last_info->pack_stat.bits.full_discharge,
    bms_last_info->pack_stat.bits.full_charge, bms_last_info->poweroff_ts,
    bms_last_info->long_endurance_charge_voltage, strore_bms_info_flash_free_count());
  bms_last_info->runtime = 0;
  flash_area_close(fap);
}

void strore_bms_info_write(struct bms_t * bms)
{
  struct afe_ddt_data * data = (struct afe_ddt_data *)bms->dev->data;
  const struct afe_ddt_cfg * afe_cfg = (struct afe_ddt_cfg *)bms->dev->config;
  struct afe_last_info * bms_last_info = &data->last_info;
  struct afe_sys_info * bms_info = &data->info;
  const struct flash_area *fap, *backup_fap;
  struct flash_sector sector, backup_sector;
  int sec_cnt = 1;
  int free_cnt = strore_bms_info_flash_free_count();
  int rst = 0, retry = 3;
  uint32_t temp[4];

  k_sem_take(&data->info_lock, K_FOREVER);
  bms_last_info->voltage                        = bms_info->voltage;
  bms_last_info->temperature1                   = bms_info->temperature1;
  bms_last_info->temperature2                   = bms_info->temperature2;
  bms_last_info->temperature3                   = bms_info->temperature3;
  bms_last_info->full_charge_coulomb            = bms_info->full_charge_coulomb;
  bms_last_info->remain_coulomb                 = bms_info->remain_coulomb;
  bms_last_info->remain_soc                     = bms_info->remain_soc;
  bms_last_info->poweronCount                   += 1;
  bms_last_info->cycle_count                    = bms_info->cycle_count;
  bms_last_info->coulomb_count_mAs              = bms_info->coulomb_count_mAs;
  bms_last_info->soc_delta                      = bms_info->soc_delta;
  bms_last_info->poweroff_ts                    = bms->sync_timestamp;
  bms_last_info->pack_stat.bits.full_discharge  = bms_info->pack_stat.bits.full_discharge;
  bms_last_info->pack_stat.bits.full_charge     = bms_info->pack_stat.bits.full_charge;
  bms_last_info->build_timestamp                = bms_info->build_timestamp;
  
  if (update_long_endurance_charge_voltage_flag) {

    bms_last_info->long_endurance_charge_voltage = record_min_volt;
  
  }

  if (bms_last_info->long_endurance_charge_voltage > afe_cfg->long_endurance_charge_voltage) {

    bms_last_info->long_endurance_charge_voltage = afe_cfg->long_endurance_charge_voltage;
  
  }

  if(bms_last_info->long_endurance_charge_voltage <= 0){

    bms_last_info->long_endurance_charge_voltage = afe_cfg->long_endurance_charge_voltage;
  
  }

  if (bms_last_info->charge_coulomb >= bms_info->full_charge_coulomb && bms_last_info->discharge_coulomb >= bms_info->full_charge_coulomb) {
    bms_last_info->charge_coulomb -= bms_info->full_charge_coulomb;
    bms_last_info->discharge_coulomb -= bms_info->full_charge_coulomb;
    bms_last_info->cycle_count++;
  }

  k_sem_give(&data->info_lock);

  if (bms_last_info->magic != AFE_LAST_INFO_MAGIC) return;

  flash_area_open(BMS_INFO_AREA, &fap);
  flash_area_open(BMS_INFO_BACKUP_AREA, &backup_fap);

  flash_area_get_sectors(BMS_INFO_AREA, &sec_cnt, &sector);
  flash_area_get_sectors(BMS_INFO_BACKUP_AREA, &sec_cnt, &backup_sector);

  if (free_cnt == 0) {

    flash_area_erase(backup_fap, 0, backup_sector.fs_size);
  
    for (int i = 0; i < backup_sector.fs_size; i += sizeof(temp)) {
      flash_area_read(fap, i, temp, sizeof(temp));
      flash_area_write(backup_fap, i, temp, sizeof(temp));
    }
  
    flash_area_erase(fap, 0, sector.fs_size);
    free_cnt = strore_bms_info_flash_free_count();
  
  }

  do {
    rst = flash_area_write(fap, (free_cnt - 1) * sizeof(struct afe_last_info), bms_last_info,sizeof(struct afe_last_info));
    retry--;
  } while (rst != 0 && retry > 0);

  flash_area_close(fap);
  flash_area_close(backup_fap);
}

static void strore_bms_factory_read(struct bms_t * bms)
{
  struct afe_ddt_data * data = (struct afe_ddt_data *)bms->dev->data;
  struct afe_sys_info * bms_info = &data->info;
  struct afe_calibrate * bms_cali = &data->cali;
  const struct flash_area * fap;
  struct flash_sector sector;
  int sec_cnt = 1;

  flash_area_open(BMS_FACTORY_AREA, &fap);

  flash_area_get_sectors(BMS_FACTORY_AREA, &sec_cnt, &sector);

  flash_area_read(fap, 0, bms_cali, sizeof(struct afe_calibrate));

  LOG_DBG(
    "vol_pack_gain:%d cadc_gain:%d cadc_zero:%d "
    "temp1_offs:%d "
    "temp2_offs:%d temp3_offs:%d calibrated:%d",
    bms_cali->vol_pack_gain, bms_cali->cadc_gain, bms_cali->cadc_zero, bms_cali->temp1_offs,
    bms_cali->temp2_offs, bms_cali->temp3_offs, bms_cali->calibrated);
  if (bms_cali->calibrated != 0xaa) {
    memset(bms_cali, 0, sizeof(struct afe_calibrate));
  } else {
    bms_info->pack_stat.bits.cali = 1;
  }
  flash_area_close(fap);
}

void strore_bms_factory_write(struct bms_t * bms)
{
  struct afe_ddt_data * data = (struct afe_ddt_data *)bms->dev->data;
  struct afe_calibrate * bms_cali = &data->cali;
  const struct flash_area * fap;
  struct flash_sector sector;
  int sec_cnt = 1;

  flash_area_open(BMS_FACTORY_AREA, &fap);
  flash_area_get_sectors(BMS_FACTORY_AREA, &sec_cnt, &sector);
  flash_area_erase(fap, 0, sector.fs_size);
  flash_area_write(fap, 0, bms_cali, sizeof(struct afe_calibrate));

  LOG_DBG(
    "vol_pack_gain:%d cadc_gain:%d cadc_zero:%d temp1_offs:%d "
    "temp2_offs:%d temp3_offs:%d calibrated:%d",
    bms_cali->vol_pack_gain, bms_cali->cadc_gain, bms_cali->cadc_zero, bms_cali->temp1_offs,
    bms_cali->temp2_offs, bms_cali->temp3_offs, bms_cali->calibrated);

  flash_area_close(fap);
  
}
void strore_init(struct bms_t * bms)
{
  strore_bms_info_read(bms);
  strore_bms_factory_read(bms);
}
