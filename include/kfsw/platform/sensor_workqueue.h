#ifndef KFSW_PLATFORM_SENSOR_WORKQUEUE_H
#define KFSW_PLATFORM_SENSOR_WORKQUEUE_H

/**
 * @defgroup kfsw_platform_sensor_workqueue Sensor workqueue
 * @ingroup kfsw_platform
 * @{
 */

#include <zephyr/kernel.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Get the sensor queue shared by all default sensor consumers.
 *
 * Requires CONFIG_KFSW_SENSOR_WORKQUEUE. Started once at POST_KERNEL before
 * application initialization. Submit from APPLICATION initialization or later.
 * Consumers own their work items and must not stop or drain this queue.
 * A blocking driver delays every consumer; cache readers must not wait on I/O.
 *
 * @return The statically allocated shared sensor queue.
 */
struct k_work_q *kfsw_sensor_workqueue_get(void);

/** @} */

#ifdef __cplusplus
}
#endif

#endif
