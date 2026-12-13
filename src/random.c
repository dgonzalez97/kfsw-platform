#include <errno.h>

#include <kfsw/platform/random.h>
#if CONFIG_KFSW_PLATFORM_SECURE_RANDOM
#include <zephyr/random/random.h>
#endif

int kfsw_platform_random(void *data, size_t size)
{
	if ((data == NULL) && (size != 0U)) {
		return -EINVAL;
	}
#if CONFIG_KFSW_PLATFORM_SECURE_RANDOM
	return sys_csrand_get(data, size);
#else
	return -ENOTSUP;
#endif
}
