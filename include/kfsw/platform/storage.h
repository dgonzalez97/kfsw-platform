#ifndef KFSW_PLATFORM_STORAGE_H
#define KFSW_PLATFORM_STORAGE_H

/**
 * @addtogroup kfsw_platform_storage
 * @{
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KFSW_STORAGE_MOUNT_POINT "/kfsw"

/** RAM scratch volume, empty after every boot. */
#define KFSW_STORAGE_TMP_MOUNT_POINT KFSW_STORAGE_MOUNT_POINT "/tmp"

/** @brief Runtime information for the mounted K-FSW storage volume. */
struct kfsw_storage_info {
	/** Filesystem implementation name. */
	const char *filesystem;
	/** Zephyr flash device name, or "unavailable" before initialization. */
	const char *backend;
	/** Filesystem mount point. */
	const char *mount_point;
	/** Whether the storage volume is currently mounted and usable. */
	bool ready;
	/** Total filesystem capacity in bytes, or zero while unmounted. */
	uint64_t total_bytes;
	/** Available filesystem capacity in bytes, or zero while unmounted. */
	uint64_t free_bytes;
};

/**
 * @brief Initialize the configured flash storage backend.
 *
 * Repeated successful calls are harmless. This does not mount or format the
 * filesystem.
 *
 * @retval 0 The backend is initialized and available.
 * @return A negative errno value on failure.
 */
int kfsw_storage_init(void);

/**
 * @brief Mount the K-FSW storage volume.
 *
 * Repeated successful calls are harmless. If the initial no-format mount
 * reports a corrupt filesystem and every byte in the partition still has the
 * flash erase value, the partition is treated as first-boot media, formatted,
 * and mounted once more. Non-erased media is never automatically formatted.
 *
 * @retval 0 The volume is mounted and ready.
 * @return A negative errno value on failure.
 */
int kfsw_storage_mount(void);

/**
 * @brief Unmount the K-FSW storage volume.
 *
 * Repeated calls while unmounted are harmless.
 *
 * @retval 0 The volume is unmounted.
 * @return A negative errno value on failure.
 */
int kfsw_storage_unmount(void);

/**
 * @brief Empty the K-FSW storage volume, or repair one that does not mount.
 *
 * Every file is lost and the volume is mounted afterwards. Only the filesystem is
 * written: with CONFIG_KFSW_STORAGE_ZMS_DISK the boot records that share its
 * partition stay. Other threads wait while it runs, and then find no files.
 *
 * @retval 0 The volume is empty and mounted.
 * @retval -EBUSY A file or directory is open; nothing was changed.
 * @return Another negative errno value on failure; the volume is then not mounted.
 */
int kfsw_storage_format(void);

/** @return true when the K-FSW volume is mounted and usable. */
bool kfsw_storage_is_ready(void);

/**
 * @brief Read current K-FSW storage information.
 *
 * Capacity values are reported only while the volume is mounted.
 *
 * @param[out] info Storage information.
 *
 * @retval 0 Information was returned successfully.
 * @retval -EINVAL @p info is NULL.
 * @return A negative errno value if mounted volume statistics cannot be read.
 */
int kfsw_storage_get_info(struct kfsw_storage_info *info);

/**
 * @brief Format and mount the RAM scratch volume at KFSW_STORAGE_TMP_MOUNT_POINT.
 *
 * It is formatted on every call, so it starts empty after a reset even where
 * the RAM keeps its contents. Repeated calls while mounted are harmless.
 *
 * @retval 0 The volume is mounted and empty.
 * @retval -ENOTSUP The composition has no RAM volume.
 * @return A negative errno value on failure.
 */
int kfsw_storage_tmp_mount(void);

/**
 * @brief Read the RAM scratch volume's information, as kfsw_storage_get_info().
 *
 * @retval -ENOTSUP The composition has no RAM volume.
 */
int kfsw_storage_get_tmp_info(struct kfsw_storage_info *info);

#ifdef __cplusplus
}
#endif

/** @} */

#endif
