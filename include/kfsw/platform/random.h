#ifndef KFSW_PLATFORM_RANDOM_H
#define KFSW_PLATFORM_RANDOM_H

/**
 * @defgroup kfsw_platform_random Secure random
 * @ingroup kfsw_platform
 * @{
 */

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Fill a buffer from the platform's secure random source.
 *
 * Thread context only; the entropy source may block. Requires
 * CONFIG_KFSW_PLATFORM_RANDOM. Test entropy generators are never accepted.
 * Callers must discard the buffer on failure, even if part was filled.
 *
 * @param data Destination, which may be NULL only when size is zero.
 * @param size Number of bytes to fill.
 * @return 0 on success, -EINVAL for a NULL nonempty destination, -ENOTSUP
 *         without a secure backend, or a negative errno from the backend.
 */
int kfsw_platform_random(void *data, size_t size);

/** @} */

#ifdef __cplusplus
}
#endif

#endif
