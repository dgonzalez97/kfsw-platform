#ifndef KFSW_PLATFORM_BOOT_STORE_H
#define KFSW_PLATFORM_BOOT_STORE_H

/**
 * @defgroup kfsw_platform_boot_store Early boot flash store
 * @ingroup kfsw_platform
 * @{
 */

#include <stdbool.h>
#include <stdint.h>

/**
 * Open the dedicated early-boot flash record. No filesystem is required.
 * Mount errors are returned without formatting or automatic repair.
 */
int kfsw_boot_store_open(void);
/**
 * Read both budget bytes atomically: the newest record in NVS history that is
 * intact and sensible (max 3, 5 or 10; left <= max). Returns -ENOENT for an
 * empty store and -EBADMSG when every kept record is damaged.
 */
int kfsw_boot_store_read(uint8_t *left, uint8_t *maximum);
/** Persist both budget bytes atomically; negative errno on failure. */
int kfsw_boot_store_write(uint8_t left, uint8_t maximum);

/** Read the guard; -ENOENT means absent, -EBADMSG means malformed. */
int kfsw_boot_store_read_golden_pending(bool *pending);
/** Persist the guard atomically; negative errno on failure. */
int kfsw_boot_store_write_golden_pending(bool pending);

/** @} */

#endif
