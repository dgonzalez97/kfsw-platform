#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/fs/fs.h>
#include <zephyr/fs/littlefs.h>
#include <zephyr/kernel.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/util.h>

#include <kfsw/platform/storage.h>

#define KFSW_STORAGE_PARTITION_NODE DT_CHOSEN(kfsw_storage_partition)
#define KFSW_STORAGE_PARTITION_ID DT_FIXED_PARTITION_ID(KFSW_STORAGE_PARTITION_NODE)
#define KFSW_STORAGE_ERASE_SCAN_CHUNK_SIZE 64U

BUILD_ASSERT(DT_NODE_EXISTS(KFSW_STORAGE_PARTITION_NODE),
	     "kfsw,storage-partition must select a fixed partition");

BUILD_ASSERT(!IS_ENABLED(CONFIG_KFSW_STORAGE_ZMS) || IS_ENABLED(CONFIG_KFSW_STORAGE_ZMS_DISK),
	     "LittleFS on a ZMS partition requires KFSW_STORAGE_ZMS_DISK");
#if CONFIG_KFSW_BOOT_STORE && !CONFIG_KFSW_STORAGE_ZMS
#define BUDGET_NODE DT_CHOSEN(kfsw_boot_budget_partition)
BUILD_ASSERT(!DT_SAME_NODE(DT_PARENT(BUDGET_NODE), DT_PARENT(KFSW_STORAGE_PARTITION_NODE)) ||
		     DT_REG_ADDR(BUDGET_NODE) + DT_REG_SIZE(BUDGET_NODE) <=
			     DT_REG_ADDR(KFSW_STORAGE_PARTITION_NODE) ||
		     DT_REG_ADDR(KFSW_STORAGE_PARTITION_NODE) +
				     DT_REG_SIZE(KFSW_STORAGE_PARTITION_NODE) <=
			     DT_REG_ADDR(BUDGET_NODE),
	     "LittleFS must not overlap the NVS boot store");
#endif

#if CONFIG_KFSW_STORAGE_ZMS_DISK
#include <zephyr/storage/disk_access.h>

#include "storage_zms_disk.h"
FS_LITTLEFS_DECLARE_CUSTOM_CONFIG(kfsw_storage_littlefs, 4, KFSW_STORAGE_ZMS_SECTOR_SIZE,
				  KFSW_STORAGE_ZMS_SECTOR_SIZE, KFSW_STORAGE_ZMS_SECTOR_SIZE, 8);
#define STORAGE_DEVICE ((void *)KFSW_STORAGE_ZMS_DISK_NAME)
#define STORAGE_FLAGS (FS_MOUNT_FLAG_NO_FORMAT | FS_MOUNT_FLAG_USE_DISK_ACCESS)
#else
FS_LITTLEFS_DECLARE_DEFAULT_CONFIG(kfsw_storage_littlefs);
#define STORAGE_DEVICE ((void *)KFSW_STORAGE_PARTITION_ID)
#define STORAGE_FLAGS FS_MOUNT_FLAG_NO_FORMAT
#endif

static struct fs_mount_t kfsw_storage_mount_point = {
	.type = FS_LITTLEFS,
	.fs_data = &kfsw_storage_littlefs,
	.storage_dev = STORAGE_DEVICE,
	.mnt_point = KFSW_STORAGE_MOUNT_POINT,
	.flags = STORAGE_FLAGS,
};

K_MUTEX_DEFINE(kfsw_storage_lock);

static bool kfsw_storage_initialized;
static bool kfsw_storage_ready;
static const char *kfsw_storage_backend = "unavailable";

#if !CONFIG_KFSW_STORAGE_ZMS_DISK
static int (*driver_program)(const struct lfs_config *config, lfs_block_t block, lfs_off_t offset,
			     const void *buffer, lfs_size_t size);
static int (*driver_erase)(const struct lfs_config *config, lfs_block_t block);

/*
 * LittleFS moves data off a block that reports itself corrupt. It does not
 * recover from any other error: the next write then stops on an assertion, so
 * one bad flash cell would restart the node at every boot.
 */
static int bad_block(int result)
{
	return (result == LFS_ERR_IO) ? LFS_ERR_CORRUPT : result;
}

static int program_block(const struct lfs_config *config, lfs_block_t block, lfs_off_t offset,
			 const void *buffer, lfs_size_t size)
{
	return bad_block(driver_program(config, block, offset, buffer, size));
}

static int erase_block(const struct lfs_config *config, lfs_block_t block)
{
	return bad_block(driver_erase(config, block));
}
#endif

static int storage_mount_filesystem(void)
{
	int result = fs_mount(&kfsw_storage_mount_point);

#if !CONFIG_KFSW_STORAGE_ZMS_DISK
	if (result == 0) {
		struct lfs_config *config = &kfsw_storage_littlefs.cfg;

		/* Every mount puts the driver's own functions back. */
		driver_program = config->prog;
		driver_erase = config->erase;
		config->prog = program_block;
		config->erase = erase_block;
	}
#endif
	return result;
}

static int storage_init_locked(void)
{
	const struct flash_area *area;
	const struct device *device;
	int result;

	if (kfsw_storage_initialized) {
		return 0;
	}

	result = flash_area_open(KFSW_STORAGE_PARTITION_ID, &area);
	if (result != 0) {
		return result;
	}

	device = flash_area_get_device(area);
	if ((device == NULL) || !device_is_ready(device)) {
		flash_area_close(area);
		return -ENODEV;
	}

	kfsw_storage_backend = device->name;
	kfsw_storage_initialized = true;
	flash_area_close(area);
	return 0;
}

static int storage_partition_is_erased(bool *is_erased)
{
#if CONFIG_KFSW_STORAGE_ZMS_DISK
	return kfsw_storage_zms_is_erased(is_erased);
#else
	const struct flash_area *area;
	uint8_t data[KFSW_STORAGE_ERASE_SCAN_CHUNK_SIZE];
	size_t offset = 0U;
	int result;

	*is_erased = false;
	result = flash_area_open(KFSW_STORAGE_PARTITION_ID, &area);
	if (result != 0) {
		return result;
	}

	const uint8_t erased_value = flash_area_erased_val(area);

	while (offset < area->fa_size) {
		const size_t read_size = MIN(sizeof(data), area->fa_size - offset);

		result = flash_area_read(area, (off_t)offset, data, read_size);
		if (result != 0) {
			flash_area_close(area);
			return result;
		}

		for (size_t index = 0U; index < read_size; index++) {
			if (data[index] != erased_value) {
				flash_area_close(area);
				return 0;
			}
		}
		offset += read_size;
	}

	*is_erased = true;
	flash_area_close(area);
	return 0;
#endif
}

int kfsw_storage_init(void)
{
	int result;

	k_mutex_lock(&kfsw_storage_lock, K_FOREVER);
	result = storage_init_locked();
	k_mutex_unlock(&kfsw_storage_lock);
	return result;
}

/* Mount the volume, and format it if it cannot be mounted. */
static int mount_or_format(void)
{
	int result;

	kfsw_storage_mount_point.flags = STORAGE_FLAGS & ~FS_MOUNT_FLAG_NO_FORMAT;
	result = storage_mount_filesystem();
	kfsw_storage_mount_point.flags = STORAGE_FLAGS;
	kfsw_storage_ready = result == 0;
	return result;
}

static int release_disk(void)
{
#if CONFIG_KFSW_STORAGE_ZMS_DISK
	bool force = true;

	return disk_access_ioctl(KFSW_STORAGE_ZMS_DISK_NAME, DISK_IOCTL_CTRL_DEINIT, &force);
#else
	return 0;
#endif
}

int kfsw_storage_mount(void)
{
	bool is_erased;
	int result;

	k_mutex_lock(&kfsw_storage_lock, K_FOREVER);

	if (kfsw_storage_ready) {
		result = 0;
		goto out;
	}

	result = storage_init_locked();
	if (result != 0) {
		goto out;
	}

	kfsw_storage_mount_point.flags = STORAGE_FLAGS;
	result = storage_mount_filesystem();
	if (result == 0) {
		kfsw_storage_ready = true;
		goto out;
	}

	if (result != -EFAULT) {
		goto out;
	}

	result = storage_partition_is_erased(&is_erased);
	if ((result != 0) || !is_erased) {
		if (result == 0) {
			result = -EFAULT;
		}
		goto out;
	}

	result = mount_or_format();

out:
	if (result != 0) {
		(void)release_disk();
	}
	k_mutex_unlock(&kfsw_storage_lock);
	return result;
}

/*
 * Format in place, with the volume still mounted for Zephyr. The filesystem lock
 * is held from the check for open files to the new mount, so no other thread can
 * open or write a file in between.
 */
static int format_mounted(void)
{
	struct fs_littlefs *fs = &kfsw_storage_littlefs;
	int result;

	k_mutex_lock(&fs->mutex, K_FOREVER);
	if (fs->lfs.mlist != NULL) {
		k_mutex_unlock(&fs->mutex);
		return -EBUSY;
	}
	(void)lfs_unmount(&fs->lfs);
	result = lfs_format(&fs->lfs, &fs->cfg);
	if (result == 0) {
		result = lfs_mount(&fs->lfs, &fs->cfg);
	}
	k_mutex_unlock(&fs->mutex);
	return (result == 0) ? 0 : -EIO;
}

int kfsw_storage_format(void)
{
	int result;

	k_mutex_lock(&kfsw_storage_lock, K_FOREVER);
	result = storage_init_locked();
	if ((result == 0) && !kfsw_storage_ready) {
		result = mount_or_format();
	}
	if (result == 0) {
		result = format_mounted();
		if ((result != 0) && (result != -EBUSY)) {
			(void)fs_unmount(&kfsw_storage_mount_point);
			kfsw_storage_ready = false;
		}
	}
	if (!kfsw_storage_ready) {
		(void)release_disk();
	}
	k_mutex_unlock(&kfsw_storage_lock);
	return result;
}

int kfsw_storage_unmount(void)
{
	int result = 0;

	k_mutex_lock(&kfsw_storage_lock, K_FOREVER);
	if (kfsw_storage_ready) {
		result = fs_unmount(&kfsw_storage_mount_point);
		if (result == 0) {
			kfsw_storage_ready = false;
			result = release_disk();
		}
	}
	k_mutex_unlock(&kfsw_storage_lock);
	return result;
}

bool kfsw_storage_is_ready(void)
{
	bool ready;

	k_mutex_lock(&kfsw_storage_lock, K_FOREVER);
	ready = kfsw_storage_ready;
	k_mutex_unlock(&kfsw_storage_lock);
	return ready;
}

static int fill_info(struct kfsw_storage_info *info, const char *backend, const char *mount_point,
		     bool ready)
{
	struct fs_statvfs statistics;
	int result = 0;

	memset(info, 0, sizeof(*info));
	info->filesystem = "LittleFS";
	info->backend = backend;
	info->mount_point = mount_point;
	info->ready = ready;

	if (ready) {
		result = fs_statvfs(mount_point, &statistics);
		if (result == 0) {
			info->total_bytes =
				(uint64_t)statistics.f_frsize * (uint64_t)statistics.f_blocks;
			info->free_bytes =
				(uint64_t)statistics.f_frsize * (uint64_t)statistics.f_bfree;
		}
	}
	return result;
}

int kfsw_storage_get_info(struct kfsw_storage_info *info)
{
	int result;

	if (info == NULL) {
		return -EINVAL;
	}

	k_mutex_lock(&kfsw_storage_lock, K_FOREVER);
	result =
		fill_info(info, kfsw_storage_backend, KFSW_STORAGE_MOUNT_POINT, kfsw_storage_ready);
	k_mutex_unlock(&kfsw_storage_lock);
	return result;
}

#if CONFIG_KFSW_STORAGE_TMP
#define KFSW_STORAGE_TMP_DISK_NODE DT_CHOSEN(kfsw_tmp_disk)
#define KFSW_STORAGE_TMP_DISK_NAME DT_PROP(KFSW_STORAGE_TMP_DISK_NODE, disk_name)
#define KFSW_STORAGE_TMP_SECTOR_SIZE DT_PROP(KFSW_STORAGE_TMP_DISK_NODE, sector_size)

/* On a disk, littlefs reads, programs and caches whole sectors. */
FS_LITTLEFS_DECLARE_CUSTOM_CONFIG(kfsw_tmp_littlefs, 4, KFSW_STORAGE_TMP_SECTOR_SIZE,
				  KFSW_STORAGE_TMP_SECTOR_SIZE, KFSW_STORAGE_TMP_SECTOR_SIZE, 8);

static struct fs_mount_t kfsw_tmp_mount_point = {
	.type = FS_LITTLEFS,
	.fs_data = &kfsw_tmp_littlefs,
	.storage_dev = (void *)KFSW_STORAGE_TMP_DISK_NAME,
	.mnt_point = KFSW_STORAGE_TMP_MOUNT_POINT,
	.flags = FS_MOUNT_FLAG_USE_DISK_ACCESS,
};

static bool kfsw_tmp_ready;

int kfsw_storage_tmp_mount(void)
{
	int result = 0;

	k_mutex_lock(&kfsw_storage_lock, K_FOREVER);
	if (!kfsw_tmp_ready) {
		/* RAM such as the STM32 SRAM2 keeps its contents across a reset. */
		result = fs_mkfs(FS_LITTLEFS, (uintptr_t)KFSW_STORAGE_TMP_DISK_NAME,
				 &kfsw_tmp_littlefs, FS_MOUNT_FLAG_USE_DISK_ACCESS);
		if (result == 0) {
			result = fs_mount(&kfsw_tmp_mount_point);
		}
		kfsw_tmp_ready = result == 0;
	}
	k_mutex_unlock(&kfsw_storage_lock);
	return result;
}

int kfsw_storage_get_tmp_info(struct kfsw_storage_info *info)
{
	int result;

	if (info == NULL) {
		return -EINVAL;
	}

	k_mutex_lock(&kfsw_storage_lock, K_FOREVER);
	result = fill_info(info, KFSW_STORAGE_TMP_DISK_NAME, KFSW_STORAGE_TMP_MOUNT_POINT,
			   kfsw_tmp_ready);
	k_mutex_unlock(&kfsw_storage_lock);
	return result;
}
#else
int kfsw_storage_tmp_mount(void)
{
	return -ENOTSUP;
}

int kfsw_storage_get_tmp_info(struct kfsw_storage_info *info)
{
	ARG_UNUSED(info);
	return -ENOTSUP;
}
#endif
