#include <zephyr/init.h>
#include <kfsw/platform/sensor_workqueue.h>

static struct k_work_q sensor_queue;
BUILD_ASSERT(CONFIG_KFSW_SENSOR_WORKQUEUE_PRIORITY <= K_LOWEST_APPLICATION_THREAD_PRIO,
	     "KFSW_SENSOR_WORKQUEUE_PRIORITY must be an application priority");
static K_THREAD_STACK_DEFINE(sensor_stack, CONFIG_KFSW_SENSOR_WORKQUEUE_STACK_SIZE);

static int sensor_workqueue_init(void)
{
	k_work_queue_start(&sensor_queue, sensor_stack, K_THREAD_STACK_SIZEOF(sensor_stack),
			   CONFIG_KFSW_SENSOR_WORKQUEUE_PRIORITY, NULL);
	(void)k_thread_name_set(&sensor_queue.thread, "kfsw_sensor");
	return 0;
}

SYS_INIT(sensor_workqueue_init, POST_KERNEL, CONFIG_KERNEL_INIT_PRIORITY_DEFAULT);

struct k_work_q *kfsw_sensor_workqueue_get(void)
{
	return &sensor_queue;
}
