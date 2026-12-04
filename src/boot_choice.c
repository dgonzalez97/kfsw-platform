#include <kfsw/platform/boot_choice.h>

enum kfsw_boot_image kfsw_boot_choose(bool primary_valid, bool primary_trial, uint8_t left,
				      uint8_t *next_left, enum kfsw_boot_reason *reason)
{
	*next_left = left;
	*reason = KFSW_BOOT_REASON_NONE;
	if (!primary_valid) {
		*reason = KFSW_BOOT_REASON_PRIMARY_INVALID;
		return KFSW_BOOT_GOLDEN;
	}
	if (primary_trial || left > 0U) {
		*next_left = left > 0U ? left - 1U : 0U;
		return KFSW_BOOT_PRIMARY;
	}
	*reason = KFSW_BOOT_REASON_BUDGET;
	return KFSW_BOOT_GOLDEN;
}

enum kfsw_boot_image kfsw_boot_without_golden(bool primary_valid)
{
	return primary_valid ? KFSW_BOOT_PRIMARY : KFSW_BOOT_NONE;
}

void kfsw_boot_entry_update(struct kfsw_boot_entry *entry, enum kfsw_boot_image image,
			    enum kfsw_boot_reason reason)
{
	if (image == KFSW_BOOT_GOLDEN && entry->last_image == KFSW_BOOT_PRIMARY &&
	    entry->entries < UINT16_MAX) {
		entry->entries++;
	}
	entry->last_image = (uint8_t)image;
	entry->reason = (uint8_t)reason;
}
