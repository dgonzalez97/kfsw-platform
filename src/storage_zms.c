#include <errno.h>
#include <string.h>

#include <zephyr/drivers/flash.h>
#include <zephyr/kernel.h>
#include <zephyr/kvss/zms.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>
#include <zephyr/sys/util.h>

#include "storage_zms.h"

#define ZMS_PARTITION DT_CHOSEN(kfsw_storage_partition)
#define SECTOR_COUNT CONFIG_KFSW_STORAGE_ZMS_SECTOR_COUNT
#define PHYSICAL_SECTOR_SIZE (DT_REG_SIZE(ZMS_PARTITION) / 2U)
#define ZMS_HEADER_SIZE 16U
#define ZMS_HEADER_METADATA 0x4201U
#define ZMS_METADATA_BUDGET 256U

BUILD_ASSERT(IS_ENABLED(CONFIG_LITTLE_ENDIAN), "Pinned ZMS format uses native byte order");
BUILD_ASSERT(!IS_ENABLED(CONFIG_ZMS_ID_64BIT), "Recognition supports 32-bit ZMS IDs only");
BUILD_ASSERT(DT_REG_SIZE(ZMS_PARTITION) % 2U == 0U);
BUILD_ASSERT(SECTOR_COUNT *(KFSW_STORAGE_ZMS_SECTOR_SIZE + 32U) + ZMS_METADATA_BUDGET <
		     PHYSICAL_SECTOR_SIZE,
	     "One physical sector must hold the whole logical live set");

BUILD_ASSERT(SECTOR_COUNT < KFSW_STORAGE_ZMS_BUDGET_ID);

static struct zms_fs store;
K_MUTEX_DEFINE(store_lock);
static uint8_t scan_buffer[256];

/* Pinned Zephyr v4.4.0: empty ATE at the end of each physical sector.
 * Recognize only its framing, CRC and version; ZMS owns recovery and GC.
 */
static int recognize(const struct flash_area *area)
{
	const size_t write_size = flash_get_write_block_size(area->fa_dev);
	const size_t ate_size = ROUND_UP(ZMS_HEADER_SIZE, write_size);
	uint8_t header[ZMS_HEADER_SIZE];
	bool recognized = false;
	bool blank = true;
	int result;

	for (size_t offset = 0U; offset < area->fa_size; offset += sizeof(scan_buffer)) {
		const size_t size = MIN(sizeof(scan_buffer), area->fa_size - offset);

		result = flash_area_read(area, offset, scan_buffer, size);
		if (result != 0) {
			return result;
		}
		for (size_t index = 0U; index < size; index++) {
			blank &= scan_buffer[index] == flash_area_erased_val(area);
		}
	}
	if (blank) {
		return 0;
	}

	for (size_t sector = 0U; sector < 2U; sector++) {
		result = flash_area_read(area, (sector + 1U) * PHYSICAL_SECTOR_SIZE - ate_size,
					 header, sizeof(header));
		if (result != 0) {
			return result;
		}
		if (header[0] != crc8_ccitt(0xff, header + 1U, sizeof(header) - 1U) ||
		    sys_get_le16(header + 2U) != UINT16_MAX ||
		    sys_get_le32(header + 4U) != UINT32_MAX) {
			continue;
		}
		if (sys_get_le32(header + 12U) != ZMS_HEADER_METADATA) {
			return -EPROTONOSUPPORT;
		}
		recognized = true;
	}
	return recognized ? 0 : -EFAULT;
}

int kfsw_storage_zms_open(void)
{
	const struct flash_area *area;
	struct flash_pages_info page;
	int result;

	k_mutex_lock(&store_lock, K_FOREVER);
	if (store.ready) {
		result = 0;
		goto out;
	}
	result = flash_area_open(DT_FIXED_PARTITION_ID(ZMS_PARTITION), &area);
	if (result != 0) {
		goto out;
	}
	if (!device_is_ready(area->fa_dev)) {
		result = -ENODEV;
		goto close;
	}
	const size_t write_size = flash_get_write_block_size(area->fa_dev);

	if (write_size == 0U || write_size > 32U || flash_area_erased_val(area) != 0xff) {
		result = -ENOTSUP;
		goto close;
	}
	/* Check every erase page, including the partition end, before mounting. */
	for (size_t offset = 0U; offset < area->fa_size; offset += page.size) {
		result = flash_get_page_info_by_offs(area->fa_dev, area->fa_off + offset, &page);
		if (result != 0) {
			goto close;
		}
		if (page.start_offset != area->fa_off + offset ||
		    PHYSICAL_SECTOR_SIZE % page.size != 0U) {
			result = -EINVAL;
			goto close;
		}
	}
	result = recognize(area);
	if (result == 0) {
		memset(&store, 0, sizeof(store));
		store.flash_device = area->fa_dev;
		store.offset = area->fa_off;
		store.sector_size = PHYSICAL_SECTOR_SIZE;
		store.sector_count = 2U;
		result = zms_mount(&store);
	}
close:
	flash_area_close(area);
out:
	k_mutex_unlock(&store_lock);
	return result;
}

bool kfsw_storage_zms_ready(void)
{
	k_mutex_lock(&store_lock, K_FOREVER);
	bool ready = store.ready;

	k_mutex_unlock(&store_lock);
	return ready;
}

void kfsw_storage_zms_close(void)
{
	k_mutex_lock(&store_lock, K_FOREVER);
	store.ready = false;
	k_mutex_unlock(&store_lock);
}

ssize_t kfsw_storage_zms_read(uint32_t id, void *data, size_t size, uint16_t age)
{
	k_mutex_lock(&store_lock, K_FOREVER);
	ssize_t result = zms_read_hist(&store, id, data, size, age);

	k_mutex_unlock(&store_lock);
	return result;
}

int kfsw_storage_zms_write(uint32_t id, const void *data, size_t size)
{
	k_mutex_lock(&store_lock, K_FOREVER);
	ssize_t written = zms_write(&store, id, data, size);
	int result = written == 0 || written == size ? 0 : (written < 0 ? (int)written : -EIO);

	if (result != 0) {
		/* A partial append must be recovered by mount before either caller continues. */
		store.ready = false;
	}
	k_mutex_unlock(&store_lock);
	return result;
}
