#include <errno.h>

#include <zephyr/drivers/flash.h>
#if CONFIG_KFSW_STORAGE_ZMS
#include "storage_zms.h"
#else
#include <zephyr/kvss/nvs.h>
#endif
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>

#include <kfsw/platform/boot_store.h>

#if CONFIG_KFSW_STORAGE_ZMS
#define STORE_ID KFSW_STORAGE_ZMS_BUDGET_ID
#define ENTRY_ID KFSW_STORAGE_ZMS_ENTRY_ID
#else
#define STORE_NODE DT_CHOSEN(kfsw_boot_budget_partition)
#define STORE_ID 1U
#define ENTRY_ID 3U
#endif
#define ENTRY_SIZE 10U
#define RECORD_SIZE 8U

#if !CONFIG_KFSW_STORAGE_ZMS
BUILD_ASSERT(!IS_ENABLED(CONFIG_NVS_INIT_BAD_MEMORY_REGION),
	     "Early boot history must not be formatted on mount failure");

#define PAGE_SHIFT 16U /* NVS addresses: page above, offset below */
#define NVS_ENTRY_SIZE 8U
#define NVS_MARKER_ID 0xffffU
#define WRITE_ATTEMPTS 4U
/* More than one attempt at both records and the marker takes. */
#define COLLECTION_ROOM 384U

static struct nvs_fs store;

static int mount_store(void);

int kfsw_boot_store_open(void)
{
	const struct flash_area *area;
	struct flash_pages_info page;
	int result;

	if (store.ready) {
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
		result = mount_store();
	}
	flash_area_close(area);
	return result;
}

#else
int kfsw_boot_store_open(void)
{
	return kfsw_storage_zms_open();
}
#endif

static bool store_ready(void)
{
#if CONFIG_KFSW_STORAGE_ZMS
	return kfsw_storage_zms_ready();
#else
	/* A refused close invalidates the mounted cursors. */
	return store.ready;
#endif
}

static ssize_t read_record(uint32_t id, uint8_t *record, size_t size, uint16_t age)
{
#if CONFIG_KFSW_STORAGE_ZMS
	return kfsw_storage_zms_read(id, record, size, age);
#else
	return nvs_read_hist(&store, (uint16_t)id, record, size, age);
#endif
}

#if !CONFIG_KFSW_STORAGE_ZMS
static off_t entry_offset(uint32_t page, uint32_t from_end)
{
	const size_t size =
		ROUND_UP(NVS_ENTRY_SIZE, flash_get_write_block_size(store.flash_device));

	return store.offset + (off_t)((page + 1U) * store.sector_size - from_end * size);
}

static bool entry_erased(uint32_t page, uint32_t from_end)
{
	uint64_t entry;

	return flash_read(store.flash_device, entry_offset(page, from_end), &entry,
			  sizeof(entry)) != 0 ||
	       entry == UINT64_MAX;
}

/* STM32L4 flash takes zero over a cell that a reset left half written. */
static int zero_entry(uint32_t page, uint32_t from_end)
{
	static const uint64_t zero[4]; /* the largest write block NVS takes */

	return flash_write(
		store.flash_device, entry_offset(page, from_end), zero,
		ROUND_UP(NVS_ENTRY_SIZE, flash_get_write_block_size(store.flash_device)));
}

/*
 * A mount restarts an interrupted collection from the same first cell, so a bad
 * cell there stops it every time. The old page is closed and complete, and NVS
 * stands after the bad cell in the new one: write the records there. Only the
 * marker lets the next mount erase the old page. A cut before it loses nothing.
 */
static int finish_collection(void)
{
	const uint32_t page = store.ate_wra >> PAGE_SHIFT;
	const uint8_t marker = 0U;
	struct kfsw_boot_entry entry;
	uint8_t left;
	uint8_t maximum;
	int result = -EIO;

	if (entry_erased(page ^ 1U, 1U) || !entry_erased(page, 1U)) {
		return -EIO;
	}
	const int budget_read = kfsw_boot_store_read(&left, &maximum);
	const int entry_read = kfsw_boot_store_read_entry(&entry);

	if ((budget_read != 0 && budget_read != -ENOENT && budget_read != -EBADMSG) ||
	    (entry_read != 0 && entry_read != -ENOENT && entry_read != -EBADMSG)) {
		return -EIO;
	}
	for (unsigned int attempt = 0U; attempt < WRITE_ATTEMPTS && result != 0; attempt++) {
		if (store.ate_wra < store.data_wra + COLLECTION_ROOM) {
			return -EIO;
		}
		/* NVS skips a value equal to the old page's, unless deleted first. */
		if (nvs_delete(&store, STORE_ID) != 0 || nvs_delete(&store, ENTRY_ID) != 0 ||
		    (budget_read == 0 && kfsw_boot_store_write(left, maximum) != 0) ||
		    (entry_read == 0 && kfsw_boot_store_write_entry(&entry) != 0)) {
			continue;
		}
		/* A mount takes page 1 for unused when its first entry is erased. */
		if (page == 1U && entry_erased(page, 2U) && zero_entry(page, 2U) != 0) {
			return -EIO;
		}
		/* An empty entry with this ID is the marker NVS looks for. */
		if (nvs_write(&store, NVS_MARKER_ID, &marker, sizeof(marker)) >= 0) {
			result = nvs_delete(&store, NVS_MARKER_ID);
		}
	}
	return result;
}

static int mount_store(void)
{
	int result = nvs_mount(&store);

	if (result != 0) {
		store.ready = true;
		if (finish_collection() == 0) {
			result = nvs_mount(&store);
		}
		store.ready = result == 0;
	}
	return result;
}
#endif

static int write_record(uint32_t id, const uint8_t *record, size_t size)
{
#if CONFIG_KFSW_STORAGE_ZMS
	return kfsw_storage_zms_write(id, record, size);
#else
	int result = 0;

	for (unsigned int attempt = 0U; attempt < WRITE_ATTEMPTS; attempt++) {
		const uint32_t page = store.ate_wra >> PAGE_SHIFT;
		const ssize_t written = nvs_write(&store, (uint16_t)id, record, size);

		if (written >= 0) {
			return written == 0 || written == size ? 0 : -EIO;
		}
		result = (int)written;
		if (!store.ready) {
			/* The cell that closes a full page refused. Zero closes it too. */
			(void)zero_entry(page, 1U);
		} else if (page == (store.ate_wra >> PAGE_SHIFT)) {
			/* NVS is past the refused cell and tries the next one. */
			continue;
		}
		/* The new page is incomplete: nothing may be added to it or erased. */
		store.ready = false;
		const int mounted = mount_store();

		if (mounted != 0) {
			return mounted;
		}
	}
	return result;
#endif
}

static bool budget_record_valid(const uint8_t *record, ssize_t length)
{
	if (length != RECORD_SIZE) {
		return false;
	}
	const uint8_t left = record[2];
	const uint8_t maximum = record[3];

	return record[0] == 'B' && record[1] == 1U &&
	       sys_get_le32(&record[4]) == crc32_ieee(record, 4U) &&
	       (maximum == 3U || maximum == 5U || maximum == 10U) && left <= maximum;
}

/*
 * Newest valid record, walking store history (B204): a damaged latest record
 * continues from the last good count instead of granting a failing image a
 * full budget again. -ENOENT when nothing was ever written; -EBADMSG when
 * every kept entry is damaged (the caller then uses the compiled maximum).
 */
int kfsw_boot_store_read(uint8_t *left, uint8_t *maximum)
{
	uint8_t record[RECORD_SIZE];
	ssize_t result;

	if (!store_ready()) {
		return -ENODEV;
	}
	for (uint16_t age = 0U; age <= CONFIG_KFSW_BOOT_STORE_HISTORY_MAX; age++) {
		result = read_record(STORE_ID, record, sizeof(record), age);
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

	if (!store_ready()) {
		return -ENODEV;
	}
	sys_put_le32(crc32_ieee(record, 4U), &record[4]);
	return write_record(STORE_ID, record, sizeof(record));
}

int kfsw_boot_store_read_entry(struct kfsw_boot_entry *entry)
{
	uint8_t record[ENTRY_SIZE];
	ssize_t result;

	if (!store_ready()) {
		return -ENODEV;
	}
	for (uint16_t age = 0U; age <= CONFIG_KFSW_BOOT_STORE_HISTORY_MAX; age++) {
		result = read_record(ENTRY_ID, record, sizeof(record), age);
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

	if (!store_ready()) {
		return -ENODEV;
	}
	sys_put_le16(entry->entries, &record[4]);
	sys_put_le32(crc32_ieee(record, 6U), &record[6]);
	return write_record(ENTRY_ID, record, sizeof(record));
}
