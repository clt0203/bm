#pragma once
#include <zephyr/device.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/init.h>
#include <zephyr/task_wdt/task_wdt.h>

#define WDT_NODE DT_ALIAS(watchdog0)

const struct device *const hw_wdt_dev = DEVICE_DT_GET_OR_NULL(WDT_NODE);
int task_wdt_id;
static void wdt_init(void)
{
	LOG_DBG("%s:%08x", __func__, (uint32_t)hw_wdt_dev);

	if (!device_is_ready(hw_wdt_dev)) {
		LOG_ERR("Hardware watchdog not ready; ignoring it.\n");
	}

	int ret = task_wdt_init(hw_wdt_dev);
	
	if (ret != 0) {
		LOG_ERR("task wdt init failure: %d\n", ret);
		return;
	}

	task_wdt_id = task_wdt_add(1100U, NULL, NULL);
}
