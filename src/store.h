#pragma once
#include "state.h"

#include <battery_manager_system/drivers/afe/afe.h>
void strore_init(struct bms_t *bms);

void strore_bms_info_write(struct bms_t *bms);
void strore_bms_factory_write(struct bms_t *bms);
bool strore_bms_info_read_by_idx(struct bms_t *bms, int idx, struct afe_last_info *info);
int strore_bms_info_get_count(struct bms_t *bms);
