#ifndef KFSW_STORAGE_ZMS_H
#define KFSW_STORAGE_ZMS_H

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

/* Disk IDs are 1..SECTOR_COUNT. Keep boot records outside that range. */
#define KFSW_STORAGE_ZMS_SECTOR_SIZE 4096U
#define KFSW_STORAGE_ZMS_BUDGET_ID 0x10000U
#define KFSW_STORAGE_ZMS_ENTRY_ID 0x10002U
#define KFSW_STORAGE_ZMS_ROUTES_ID 0x10003U

int kfsw_storage_zms_open(void);
bool kfsw_storage_zms_ready(void);
void kfsw_storage_zms_close(void);
ssize_t kfsw_storage_zms_read(uint32_t id, void *data, size_t size, uint16_t age);
int kfsw_storage_zms_write(uint32_t id, const void *data, size_t size);

#endif
