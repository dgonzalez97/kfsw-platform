#include <errno.h>

#if CONFIG_BOOT_FIRMWARE_LOADER
#include <zephyr/retention/bootmode.h>
#include <zephyr/sys/reboot.h>
#endif

#include <zephyr/storage/flash_map.h>
#include <bootutil/boot_hooks.h>
#include <bootutil/bootutil.h>
#include <bootutil/image.h>
#include <bootutil/bootutil_log.h>
#include <bootutil_priv.h>
#include <bootutil_loader.h>
#include <mcuboot_config/mcuboot_config.h>

#include <kfsw/platform/boot_choice.h>
#include <kfsw/platform/boot_store.h>

BOOT_LOG_MODULE_DECLARE(mcuboot);

#define GOLDEN_NODE DT_CHOSEN(kfsw_golden_partition)
#define PRIMARY_NODE DT_NODELABEL(slot0_partition)

BUILD_ASSERT(DT_SAME_NODE(DT_MTD_FROM_FIXED_PARTITION(GOLDEN_NODE),
			  DT_MTD_FROM_FIXED_PARTITION(PRIMARY_NODE)),
	     "Golden XIP requires the primary flash device");
BUILD_ASSERT(CONFIG_KFSW_BOOT_ATTEMPTS_MAX == 3 || CONFIG_KFSW_BOOT_ATTEMPTS_MAX == 5 ||
		     CONFIG_KFSW_BOOT_ATTEMPTS_MAX == 10,
	     "Unsupported attempt limit");

#if !CONFIG_BOOT_FIRMWARE_LOADER
static struct image_header golden_header;
static struct boot_loader_state golden_state;

/* Bound every read before bootutil sees the image, including unsigned TLVs. */
static bool golden_bounds(const struct flash_area *area)
{
	struct image_tlv_info info;
	uint32_t vector;
	uint32_t header = golden_header.ih_hdr_size;
	uint32_t body = golden_header.ih_img_size;
	uint32_t protected = golden_header.ih_protect_tlv_size;
	uint32_t offset;
	uintptr_t base;

	if (golden_header.ih_magic != IMAGE_MAGIC || header < sizeof(golden_header) ||
	    header > area->fa_size || body < 8U || body > area->fa_size - header ||
	    protected > area->fa_size - header - body ||
	    (golden_header.ih_flags &
	     (IMAGE_F_NON_BOOTABLE | ENCRYPTIONFLAGS | COMPRESSIONFLAGS)) != 0U) {
		return false;
	}
	offset = header + body + protected;
	if (area->fa_size - offset < sizeof(info) ||
	    flash_area_read(area, offset, &info, sizeof(info)) != 0 ||
	    info.it_magic != IMAGE_TLV_INFO_MAGIC || info.it_tlv_tot < sizeof(info) ||
	    info.it_tlv_tot > area->fa_size - offset) {
		return false;
	}
	if (flash_area_read(area, header + sizeof(uint32_t), &vector, sizeof(vector)) != 0 ||
	    flash_device_base(flash_area_get_device_id(area), &base) != 0) {
		return false;
	}
	uintptr_t start = base + area->fa_off + header;
	uintptr_t reset = vector & ~1U;

	return (vector & 1U) != 0U && reset >= start && reset < start + body;
}

static bool golden_response(struct boot_rsp *rsp)
{
	const struct flash_area *area;
	uint8_t buffer[256];
	bool valid = false;
	FIH_DECLARE(result, FIH_FAILURE);

	MCUBOOT_WATCHDOG_FEED();
	if (flash_area_open(DT_FIXED_PARTITION_ID(GOLDEN_NODE), &area) != 0) {
		return false;
	}
	if (flash_area_read(area, 0U, &golden_header, sizeof(golden_header)) != 0 ||
	    !golden_bounds(area)) {
		flash_area_close(area);
		return false;
	}
	/* Swap-using-offset's size calculation requires populated slot geometry. */
	boot_state_init(&golden_state);
	if (boot_open_all_flash_areas(&golden_state) == 0 &&
	    boot_read_sectors(&golden_state, NULL) == 0) {
		FIH_CALL(bootutil_img_validate, result, &golden_state, &golden_header, area, buffer,
			 sizeof(buffer), NULL, 0, NULL);
		valid = FIH_EQ(result, FIH_SUCCESS);
	}
	boot_close_all_flash_areas(&golden_state);
	boot_state_clear(&golden_state);
	if (valid) {
		rsp->br_hdr = &golden_header;
		rsp->br_flash_dev_id = flash_area_get_device_id(area);
		rsp->br_image_off = area->fa_off;
	}
	flash_area_close(area);
	MCUBOOT_WATCHDOG_FEED();
	return valid;
}

#endif

fih_ret boot_go_hook(struct boot_rsp *rsp)
{
	FIH_DECLARE(result, FIH_FAILURE);
#if !CONFIG_BOOT_FIRMWARE_LOADER
	struct boot_swap_state swap;
	bool golden_valid = false;
#else
	/* MCUboot consumes this request; remember it to avoid retrying invalid Golden. */
	int requested = bootmode_check(BOOT_MODE_TYPE_BOOTLOADER);
#endif
	struct kfsw_boot_entry entry = {.last_image = KFSW_BOOT_PRIMARY};
	uint8_t left = CONFIG_KFSW_BOOT_ATTEMPTS_MAX;
	uint8_t maximum = CONFIG_KFSW_BOOT_ATTEMPTS_MAX;
	uint8_t next_left;
	enum kfsw_boot_reason reason;
	bool primary_valid;
	bool trial = false;
	int status;
	bool store_ready;

	/* Finish interrupted swaps and reverts before Golden can expose FWU. */
	FIH_CALL(boot_go, result, rsp);
	primary_valid = FIH_EQ(result, FIH_SUCCESS);
#if CONFIG_BOOT_FIRMWARE_LOADER
	if (!primary_valid) {
		FIH_RET(FIH_FAILURE);
	}
	bool loader_selected = rsp->br_image_off == DT_REG_ADDR(GOLDEN_NODE);
#else
	if (!primary_valid) {
		/* NVS mount can finish garbage collection. Both invalid must not touch it. */
		if (!golden_response(rsp)) {
			BOOT_LOG_ERR("Golden unavailable");
			FIH_RET(FIH_FAILURE);
		}
		golden_valid = true;
	}
	if (primary_valid &&
	    boot_read_swap_state_by_id(DT_FIXED_PARTITION_ID(PRIMARY_NODE), &swap) == 0) {
		trial = swap.magic == BOOT_MAGIC_GOOD && swap.image_ok != BOOT_FLAG_SET;
	}
#endif
	status = kfsw_boot_store_open();
	store_ready = status == 0;
	if (store_ready) {
		status = kfsw_boot_store_read(&left, &maximum);
		store_ready = status == 0 || status == -ENOENT || status == -EBADMSG;
	}
	if (!store_ready) {
		left = maximum = CONFIG_KFSW_BOOT_ATTEMPTS_MAX;
		BOOT_LOG_WRN("Boot store unavailable: %d", status);
	} else {
		status = kfsw_boot_store_read_entry(&entry);
		if (status != 0 && status != -ENOENT && status != -EBADMSG) {
			BOOT_LOG_WRN("Boot entry unavailable: %d", status);
			store_ready = false;
			left = maximum = CONFIG_KFSW_BOOT_ATTEMPTS_MAX;
		}
	}
	enum kfsw_boot_image image =
		kfsw_boot_choose(primary_valid, trial, left, &next_left, &reason);

#if CONFIG_BOOT_FIRMWARE_LOADER
	if (loader_selected) {
		image = KFSW_BOOT_GOLDEN;
		next_left = left;
		/* A button request cannot be distinguished from invalid A by boot_go(). */
		reason = left == 0U ? KFSW_BOOT_REASON_BUDGET : KFSW_BOOT_REASON_NONE;
	} else if (image == KFSW_BOOT_GOLDEN) {
		if (requested == 0 && store_ready) {
			status = bootmode_set(BOOT_MODE_TYPE_BOOTLOADER);
			if (status == 0) {
				sys_reboot(SYS_REBOOT_COLD);
				FIH_RET(FIH_FAILURE);
			}
			BOOT_LOG_ERR("Boot mode request failed: %d", status);
		} else {
			BOOT_LOG_WRN("Recovery request unavailable or Golden invalid: %d",
				     requested);
		}
		/* Keep MCUboot's validated A fallback after a consumed request or write fault. */
		image = KFSW_BOOT_PRIMARY;
		reason = KFSW_BOOT_REASON_NONE;
	}
#else
	if (image == KFSW_BOOT_GOLDEN && !golden_valid && !golden_response(rsp)) {
		image = kfsw_boot_without_golden(primary_valid);
		reason = KFSW_BOOT_REASON_NONE;
		BOOT_LOG_ERR("Golden unavailable");
	}
	if (image == KFSW_BOOT_NONE) {
		/* Both invalid: let the armed watchdog reset panic, with no store writes. */
		FIH_RET(FIH_FAILURE);
	}
#endif
	if (store_ready) {
		if (image == KFSW_BOOT_PRIMARY && kfsw_boot_store_write(next_left, maximum) != 0) {
			BOOT_LOG_WRN("Boot budget write failed");
		}
		kfsw_boot_entry_update(&entry, image, reason);
		if (kfsw_boot_store_write_entry(&entry) != 0) {
			BOOT_LOG_WRN("Boot entry write failed");
		}
	}
	BOOT_LOG_INF("Boot choice: image=%u left=%u reason=%u entries=%u", (unsigned int)image,
		     next_left, (unsigned int)reason, entry.entries);
	FIH_RET(FIH_SUCCESS);
}
