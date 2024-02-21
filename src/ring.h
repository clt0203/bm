#pragma once

#include <zephyr/device.h>
#include <zephyr/kernel.h>

struct ring_buf {
	unsigned char *buffer;
	int head;
	int tail;
	int size;
	int element_size;
	struct k_sem lock;
};

void ring_init(struct ring_buf *rb, int size, int element_size);
void ring_write(struct ring_buf *rb, void *data);
int ring_read(struct ring_buf *rb, void *data);