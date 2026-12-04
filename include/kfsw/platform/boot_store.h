#ifndef KFSW_PLATFORM_BOOT_STORE_H
#define KFSW_PLATFORM_BOOT_STORE_H

/**
 * @defgroup kfsw_platform_boot_store Early boot flash store
 * @ingroup kfsw_platform
 * @{
 */

#include <kfsw/platform/boot_choice.h>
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

/** Read entry evidence from NVS ID 3; newest valid history wins. */
int kfsw_boot_store_read_entry(struct kfsw_boot_entry *entry);
/** Persist entry evidence atomically. Legacy ID 2 is reserved and never read. */
int kfsw_boot_store_write_entry(const struct kfsw_boot_entry *entry);

/** @} */

#endif
