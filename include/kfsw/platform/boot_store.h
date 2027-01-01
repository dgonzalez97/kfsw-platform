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
 * @brief Open the early-boot flash record.
 *
 * No filesystem is required. Mount errors are returned without formatting or
 * automatic repair.
 *
 * @retval 0 The store is open.
 * @return A negative errno from the flash or selected store driver otherwise.
 */
int kfsw_boot_store_open(void);

/**
 * @brief Read both budget bytes atomically.
 *
 * The result is the newest record in the selected store history that is intact and
 * sensible: a maximum of 3, 5 or 10, and no more left than the maximum.
 *
 * @param[out] left Boots left in the budget.
 * @param[out] maximum Size of the budget.
 *
 * @retval 0 Both bytes were read.
 * @retval -ENOENT The store is empty.
 * @retval -EBADMSG Every kept record is damaged.
 * @return Another negative errno from the driver.
 */
int kfsw_boot_store_read(uint8_t *left, uint8_t *maximum);

/**
 * @brief Persist both budget bytes atomically.
 *
 * @param left Boots left in the budget.
 * @param maximum Size of the budget.
 *
 * @retval 0 Written.
 * @retval -EINVAL Unsupported maximum or remaining attempts above the maximum.
 * @return A negative errno on failure.
 */
int kfsw_boot_store_write(uint8_t left, uint8_t maximum);

/**
 * @brief Read the entry evidence from the entry record; the newest valid record wins.
 *
 * @param[out] entry Receives the evidence.
 *
 * @retval 0 Read.
 * @return A negative errno when no valid record is held or the driver fails.
 */
int kfsw_boot_store_read_entry(struct kfsw_boot_entry *entry);

/**
 * @brief Persist the entry evidence atomically.
 *
 * NVS uses IDs 1 and 3, with legacy ID 2 reserved. Shared ZMS uses
 * IDs 0x10000 and 0x10002, isolated from the disk sector IDs.
 *
 * @param entry The evidence to write.
 *
 * @retval 0 Written.
 * @retval -EINVAL Unknown image or recovery reason.
 * @return A negative errno on failure.
 */
int kfsw_boot_store_write_entry(const struct kfsw_boot_entry *entry);

/** @} */

#endif
