#pragma once
#include <zephyr/arch/arm/aarch32/cortex_m/cmsis.h>
#include <zephyr/drivers/timer/system_timer.h>

struct _id {
	uint32_t sw_version;
	uint32_t mcu_id[3];
};

void cleanup_arm_nvic(void)
{
	/* Allow any pending interrupts to be recognized */
	__ISB();
	__disable_irq();

	/* Disable NVIC interrupts */
	for (uint8_t i = 0; i < ARRAY_SIZE(NVIC->ICER); i++) {
		NVIC->ICER[i] = 0xFFFFFFFF;
	}
	/* Clear pending NVIC interrupts */
	for (uint8_t i = 0; i < ARRAY_SIZE(NVIC->ICPR); i++) {
		NVIC->ICPR[i] = 0xFFFFFFFF;
	}
}

struct arm_vector_table {
	uint32_t msp;
	uint32_t reset;
};

void jump_to_boot(void)
{
	struct arm_vector_table *vt;

	/*application base address = bootloader base address + bootloader size*/
	vt = (struct arm_vector_table *)(CONFIG_FLASH_BASE_ADDRESS);

	LOG_DBG("vt->reset:0x%08x value:0x%08x", (uint32_t)&vt->reset, vt->reset);

	if (IS_ENABLED(CONFIG_SYSTEM_TIMER_HAS_DISABLE_SUPPORT)) {
		sys_clock_disable();
	}

	cleanup_arm_nvic(); /* cleanup NVIC registers */
	__set_MSP(vt->msp);

	__set_CONTROL(0x00); /* application will configures core on its own */
	__ISB();

	LOG_DBG("\r\n");

	((void (*)(void))vt->reset)();
}