#ifndef KFSW_PLATFORM_BOOT_CHOICE_H
#define KFSW_PLATFORM_BOOT_CHOICE_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @defgroup kfsw_platform_boot_choice Boot image choice
 * @ingroup kfsw_platform
 * @{
 */

/** Image chosen after MCUboot has finished swaps and reverts. */
enum kfsw_boot_image {
	KFSW_BOOT_PRIMARY = 0,
	KFSW_BOOT_GOLDEN = 1,
	KFSW_BOOT_NONE = 2,
};

/** Persistent reason for entering Golden. */
enum kfsw_boot_reason {
	KFSW_BOOT_REASON_NONE = 0,
	KFSW_BOOT_REASON_BUDGET = 1,
	KFSW_BOOT_REASON_PRIMARY_INVALID = 2,
};

/** Durable evidence of the last selected image and Golden transitions. */
struct kfsw_boot_entry {
	uint8_t last_image;
	uint8_t reason;
	uint16_t entries;
};

/** Choose an image and consume an attempt only for a valid primary. */
enum kfsw_boot_image kfsw_boot_choose(bool primary_valid, bool primary_trial, uint8_t left,
				      uint8_t *next_left, enum kfsw_boot_reason *reason);
/** Fall back to a valid primary, or NONE when neither image can run. */
enum kfsw_boot_image kfsw_boot_without_golden(bool primary_valid);
/** Update evidence; count PRIMARY to GOLDEN transitions, saturating at UINT16_MAX. */
void kfsw_boot_entry_update(struct kfsw_boot_entry *entry, enum kfsw_boot_image image,
			    enum kfsw_boot_reason reason);

/** @} */

#endif
