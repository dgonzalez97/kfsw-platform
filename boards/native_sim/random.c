#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/random.h>

#include <kfsw/platform/random.h>

/* Built with host headers, not Zephyr's libc. native_sim's default entropy
 * driver is a repeatable test generator.
 */
int kfsw_platform_random(void *data, size_t size)
{
	uint8_t *out = data;

	if ((data == NULL) && (size != 0U)) {
		return -EINVAL;
	}
	while (size != 0U) {
		ssize_t count = getrandom(out, size, 0);
		if (count < 0 && errno == EINTR) {
			continue;
		}
		if (count <= 0) {
			return count < 0 ? -errno : -EIO;
		}
		out += count;
		size -= (size_t)count;
	}
	return 0;
}
