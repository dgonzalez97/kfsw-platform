#include <errno.h>
#include <string.h>

#include <zephyr/drivers/disk.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/storage/disk_access.h>

#include "storage_zms.h"
#include "storage_zms_disk.h"

#define SECTOR_COUNT CONFIG_KFSW_STORAGE_ZMS_SECTOR_COUNT

K_MUTEX_DEFINE(disk_lock);
static uint8_t scan_buffer[KFSW_STORAGE_ZMS_SECTOR_SIZE];

static int initialize(struct disk_info *disk)
{
	ARG_UNUSED(disk);
	return kfsw_storage_zms_open();
}

static int status(struct disk_info *disk)
{
	int result;

	ARG_UNUSED(disk);
	k_mutex_lock(&disk_lock, K_FOREVER);
	result = kfsw_storage_zms_ready() ? DISK_STATUS_OK : DISK_STATUS_UNINIT;
	k_mutex_unlock(&disk_lock);
	return result;
}

static int read_sector(uint8_t *data, uint32_t sector)
{
	ssize_t result = kfsw_storage_zms_read(sector + 1U, data, KFSW_STORAGE_ZMS_SECTOR_SIZE, 0U);

	if (result == -ENOENT) {
		memset(data, 0xff, KFSW_STORAGE_ZMS_SECTOR_SIZE);
		return 0;
	}
	if (result < 0) {
		return result;
	}
	if (result != KFSW_STORAGE_ZMS_SECTOR_SIZE) {
		return -EIO;
	}
	return 0;
}

static bool valid_request(const void *data, uint32_t start, uint32_t count)
{
	return data != NULL && count != 0U && start < SECTOR_COUNT && count <= SECTOR_COUNT - start;
}

static int read_disk(struct disk_info *disk, uint8_t *data, uint32_t start, uint32_t count)
{
	int result = 0;

	ARG_UNUSED(disk);
	if (!valid_request(data, start, count)) {
		return -EINVAL;
	}
	k_mutex_lock(&disk_lock, K_FOREVER);
	if (!kfsw_storage_zms_ready()) {
		result = -EACCES;
		goto out;
	}
	for (uint32_t index = 0U; index < count; index++) {
		result = read_sector(data + index * KFSW_STORAGE_ZMS_SECTOR_SIZE, start + index);
		if (result != 0) {
			break;
		}
	}
out:
	k_mutex_unlock(&disk_lock);
	return result;
}

static int write_disk(struct disk_info *disk, const uint8_t *data, uint32_t start, uint32_t count)
{
	int result = 0;

	ARG_UNUSED(disk);
	if (!valid_request(data, start, count)) {
		return -EINVAL;
	}
	k_mutex_lock(&disk_lock, K_FOREVER);
	if (!kfsw_storage_zms_ready()) {
		result = -EACCES;
		goto out;
	}
	for (uint32_t index = 0U; index < count; index++) {
		result = kfsw_storage_zms_write(start + index + 1U,
						data + index * KFSW_STORAGE_ZMS_SECTOR_SIZE,
						KFSW_STORAGE_ZMS_SECTOR_SIZE);
		if (result != 0) {
			break;
		}
	}
out:
	k_mutex_unlock(&disk_lock);
	return result;
}

static int ioctl_disk(struct disk_info *disk, uint8_t command, void *buffer)
{
	int result = 0;

	if (command == DISK_IOCTL_CTRL_INIT) {
		return kfsw_storage_zms_open();
	}
	k_mutex_lock(&disk_lock, K_FOREVER);
	switch (command) {
	case DISK_IOCTL_CTRL_DEINIT:
		kfsw_storage_zms_close();
		break;
	case DISK_IOCTL_CTRL_SYNC:
		result = kfsw_storage_zms_ready() ? 0 : -EACCES;
		break;
	case DISK_IOCTL_GET_SECTOR_COUNT:
	case DISK_IOCTL_GET_SECTOR_SIZE:
	case DISK_IOCTL_GET_ERASE_BLOCK_SZ:
		if (buffer == NULL) {
			result = -EINVAL;
			break;
		}
		*(uint32_t *)buffer = command == DISK_IOCTL_GET_SECTOR_COUNT ? SECTOR_COUNT
				      : command == DISK_IOCTL_GET_SECTOR_SIZE
					      ? KFSW_STORAGE_ZMS_SECTOR_SIZE
					      : 1U;
		break;
	default:
		result = -ENOTSUP;
	}
	k_mutex_unlock(&disk_lock);
	return result;
}

int kfsw_storage_zms_is_erased(bool *is_erased)
{
	int result = 0;

	*is_erased = false;
	k_mutex_lock(&disk_lock, K_FOREVER);
	if (!kfsw_storage_zms_ready()) {
		result = -EACCES;
		goto out;
	}
	for (uint32_t sector = 0U; sector < SECTOR_COUNT; sector++) {
		result = read_sector(scan_buffer, sector);
		if (result != 0) {
			goto out;
		}
		for (size_t index = 0U; index < sizeof(scan_buffer); index++) {
			if (scan_buffer[index] != 0xff) {
				goto out;
			}
		}
	}
	*is_erased = true;
out:
	k_mutex_unlock(&disk_lock);
	return result;
}

static const struct disk_operations operations = {
	.init = initialize,
	.status = status,
	.read = read_disk,
	.write = write_disk,
	.ioctl = ioctl_disk,
};

static struct disk_info disk = {
	.name = KFSW_STORAGE_ZMS_DISK_NAME,
	.ops = &operations,
};

static int register_disk(void)
{
	return disk_access_register(&disk);
}

SYS_INIT(register_disk, POST_KERNEL, CONFIG_KERNEL_INIT_PRIORITY_DEFAULT);
