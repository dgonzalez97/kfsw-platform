#include <errno.h>

#include <zephyr/drivers/flash.h>
#include <zephyr/kvss/nvs.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>

#include <kfsw/platform/boot_store.h>

#define STORE_NODE DT_CHOSEN(kfsw_boot_budget_partition)
#define STORE_ID 1U
#define GOLDEN_ID 2U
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

int kfsw_boot_store_read_golden_pending(bool *pending)
{
	uint8_t record[RECORD_SIZE];
	ssize_t result;

	if (!ready) {
		return -ENODEV;
	}
	result = nvs_read(&store, GOLDEN_ID, record, sizeof(record));
	if (result < 0) {
		return (int)result;
	}
	if (result != sizeof(record) || record[0] != 'G' || record[1] != 1U || record[2] > 1U ||
	    record[3] != 0U || sys_get_le32(&record[4]) != crc32_ieee(record, 4U)) {
		return -EBADMSG;
	}
	*pending = record[2] != 0U;
	return 0;
}

int kfsw_boot_store_write_golden_pending(bool pending)
{
	uint8_t record[RECORD_SIZE] = {'G', 1U, pending ? 1U : 0U, 0U};
	ssize_t result;

	if (!ready) {
		return -ENODEV;
	}
	sys_put_le32(crc32_ieee(record, 4U), &record[4]);
	result = nvs_write(&store, GOLDEN_ID, record, sizeof(record));
	if (result < 0) {
		return (int)result;
	}
	return result == 0 || result == sizeof(record) ? 0 : -EIO;
}
