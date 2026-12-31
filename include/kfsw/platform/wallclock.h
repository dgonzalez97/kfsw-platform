#ifndef KFSW_PLATFORM_WALLCLOCK_H
#define KFSW_PLATFORM_WALLCLOCK_H

/**
 * @defgroup kfsw_platform_wallclock Wall clock
 * @ingroup kfsw_platform
 *
 * Wall time from the RTC named by the `kfsw,rtc` chosen node. Retention
 * depends on the RTC, board configuration and backup supply. Without an RTC
 * the calls return -ENOTSUP.
 * @{
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Whether an RTC is configured.
 *
 * @return True when the composition names a wall clock.
 */
bool kfsw_wallclock_is_present(void);

/**
 * @brief Read the wall clock.
 *
 * @param[out] seconds Unix seconds. Unchanged on failure.
 * @retval 0 Read, and the value had been set.
 * @retval -EINVAL A NULL destination with an RTC configured.
 * @retval -ERANGE Invalid calendar fields or a time before the epoch.
 * @retval -ENOTSUP No wall clock in this composition.
 * @retval -ENODATA The clock is running but was never set.
 * @retval <0 An errno from the driver.
 */
int kfsw_wallclock_get(int64_t *seconds);

/**
 * @brief Set the wall clock.
 *
 * @param seconds Non-negative Unix seconds.
 * @retval 0 Set.
 * @retval -EINVAL A time before the epoch or a failed UTC conversion.
 * @retval -ERANGE The conversion would truncate the timestamp.
 * @retval -ENOTSUP No wall clock in this composition.
 * @retval <0 An errno from the driver.
 */
int kfsw_wallclock_set(int64_t seconds);

#ifdef __cplusplus
}
#endif

/** @} */

#endif /* KFSW_PLATFORM_WALLCLOCK_H */
