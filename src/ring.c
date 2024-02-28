#include "ring.h"

#include <string.h>

#define LOG_LEVEL CONFIG_BMS_DDT_LOG_LEVEL
#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(ring);

void ring_init(struct ring_buf *rb, int size, int element_size)
{
	rb->buffer = (unsigned char *)k_malloc(size * element_size);
	__ASSERT(rb->buffer != 0, "");
	rb->head = 0;
	rb->tail = 0;
	rb->size = size;
	rb->element_size = element_size;
	k_sem_init(&rb->lock, 1, 1);
}

int ring_read(struct ring_buf *rb, void *data)
{
	unsigned char *src;

	if (rb->head == rb->tail) {
		return -1;
	}

	k_sem_take(&rb->lock, K_FOREVER);

	src = rb->buffer + (rb->head * rb->element_size);
	memcpy(data, src, rb->element_size);
	rb->head = (rb->head + 1) % rb->size;

	k_sem_give(&rb->lock);
	return rb->element_size;
};

int ring_write(struct ring_buf *rb, void *data)
{
	unsigned char *dest;

	int next = (rb->tail + 1) % rb->size;
	if (next == rb->head) {
		// LOG_ERR("ring full");
		return -1;
	}

	k_sem_take(&rb->lock, K_FOREVER);

	dest = rb->buffer + (rb->tail * rb->element_size);
	memcpy(dest, data, rb->element_size);
	rb->tail = next;

	k_sem_give(&rb->lock);
	return 0;
};