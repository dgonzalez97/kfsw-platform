#include <errno.h>

#include <zephyr/drivers/flash.h>
#include <zephyr/kvss/nvs.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>

#include <kfsw/platform/boot_store.h>

#define STORE_NODE DT_CHOSEN(kfsw_boot_budget_partition)
#define STORE_ID 1U
#define ENTRY_ID 3U
#define ENTRY_SIZE 10U
#define RECORD_SIZE 8U

BUILD_ASSERT(!IS_ENABLED(CONFIG_NVS_INIT_BAD_MEMORY_REGION),
	     "Early boot history must not be formatted on mount failure");

static struct nvs_fs store;
static bool ready;

int kfsw_boot_store_open(void)
{
	const struct flash_area *area;
	struct flash_pages_info page;
	int result;

	if (ready) {
		return 0;
	}
	result = flash_area_open(DT_FIXED_PARTITION_ID(STORE_NODE), &area);
	if (result != 0) {
		return result;
	}
	store.flash_device = flash_area_get_device(area);
	result = flash_get_page_info_by_offs(store.flash_device, area->fa_off, &page);
	if (result == 0 && (area->fa_size != 2U * page.size || page.size > UINT16_MAX)) {
		result = -EINVAL;
	}
	if (result == 0) {
		store.offset = area->fa_off;
		store.sector_size = (uint16_t)page.size;
		store.sector_count = 2U;
		result = nvs_mount(&store);
	}
	flash_area_close(area);
	ready = result == 0;
	return result;
}

static bool budget_record_valid(const uint8_t *record, ssize_t length)
{
	const uint8_t left = record[2];
	const uint8_t maximum = record[3];

	return length == RECORD_SIZE && record[0] == 'B' && record[1] == 1U &&
	       sys_get_le32(&record[4]) == crc32_ieee(record, 4U) &&
	       (maximum == 3U || maximum == 5U || maximum == 10U) && left <= maximum;
}

/*
 * Newest valid record, walking NVS history (B204): a damaged latest record
 * continues from the last good count instead of granting a failing image a
 * full budget again. -ENOENT when nothing was ever written; -EBADMSG when
 * every kept entry is damaged (the caller then uses the compiled maximum).
 */
int kfsw_boot_store_read(uint8_t *left, uint8_t *maximum)
{
	uint8_t record[RECORD_SIZE];
	ssize_t result;

	if (!ready) {
		return -ENODEV;
	}
	for (uint16_t age = 0U; age <= CONFIG_KFSW_BOOT_STORE_HISTORY_MAX; age++) {
		result = nvs_read_hist(&store, STORE_ID, record, sizeof(record), age);
		if (result == -ENOENT) {
			return (age == 0U) ? -ENOENT : -EBADMSG;
		}
		if (result < 0) {
			return (int)result;
		}
		if (budget_record_valid(record, result)) {
			*left = record[2];
			*maximum = record[3];
			return 0;
		}
	}
	return -EBADMSG;
}

int kfsw_boot_store_write(uint8_t left, uint8_t maximum)
{
	uint8_t record[RECORD_SIZE] = {'B', 1U, left, maximum};
	ssize_t result;

	if (!ready) {
		return -ENODEV;
	}
	sys_put_le32(crc32_ieee(record, 4U), &record[4]);
	result = nvs_write(&store, STORE_ID, record, sizeof(record));
	return result < 0 ? (int)result : 0;
}

int kfsw_boot_store_read_entry(struct kfsw_boot_entry *entry)
{
	uint8_t record[ENTRY_SIZE];
	ssize_t result;

	if (!ready) {
		return -ENODEV;
	}
	for (uint16_t age = 0U; age <= CONFIG_KFSW_BOOT_STORE_HISTORY_MAX; age++) {
		result = nvs_read_hist(&store, ENTRY_ID, record, sizeof(record), age);
		if (result == -ENOENT) {
			return age == 0U ? -ENOENT : -EBADMSG;
		}
		if (result < 0) {
			return (int)result;
		}
		if (result == ENTRY_SIZE && record[0] == 'G' && record[1] == 2U &&
		    record[2] <= KFSW_BOOT_GOLDEN &&
		    record[3] <= KFSW_BOOT_REASON_PRIMARY_INVALID &&
		    sys_get_le32(&record[6]) == crc32_ieee(record, 6U)) {
			entry->last_image = record[2];
			entry->reason = record[3];
			entry->entries = sys_get_le16(&record[4]);
			return 0;
		}
	}
	return -EBADMSG;
}

int kfsw_boot_store_write_entry(const struct kfsw_boot_entry *entry)
{
	uint8_t record[ENTRY_SIZE] = {'G', 2U, entry->last_image, entry->reason};
	ssize_t result;

	if (!ready) {
		return -ENODEV;
	}
	sys_put_le16(entry->entries, &record[4]);
	sys_put_le32(crc32_ieee(record, 6U), &record[6]);
	result = nvs_write(&store, ENTRY_ID, record, sizeof(record));
	if (result < 0) {
		return (int)result;
	}
	return result == 0 || result == sizeof(record) ? 0 : -EIO;
}
