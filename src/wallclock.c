#if defined(CONFIG_NATIVE_LIBC) && !defined(_POSIX_C_SOURCE)
/* Request gmtime_r from the host libc in strict C mode. */
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/sys/util.h>
#include <zephyr/sys/timeutil.h>

#include <kfsw/platform/wallclock.h>

#if DT_HAS_CHOSEN(kfsw_rtc) && defined(CONFIG_RTC)

#include <zephyr/drivers/rtc.h>

/* Wall clock on the RTC. The counter survives a software reset. */
static const struct device *const rtc_device = DEVICE_DT_GET(DT_CHOSEN(kfsw_rtc));

bool kfsw_wallclock_is_present(void)
{
	return device_is_ready(rtc_device);
}

/* timeutil_timegm64 would silently turn an invalid date into another day. */
static bool valid_calendar(const struct rtc_time *value)
{
	static const uint8_t month_days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	uint32_t year;
	int last_day;

	if ((value->tm_year < 1970 - TIME_UTILS_BASE_YEAR) || !IN_RANGE(value->tm_mon, 0, 11) ||
	    !IN_RANGE(value->tm_hour, 0, 23) || !IN_RANGE(value->tm_min, 0, 59) ||
	    !IN_RANGE(value->tm_sec, 0, 59)) {
		return false;
	}

	year = (uint32_t)value->tm_year + TIME_UTILS_BASE_YEAR;
	last_day = month_days[value->tm_mon];
	if ((value->tm_mon == 1) && (year % 4U == 0U) &&
	    ((year % 100U != 0U) || (year % 400U == 0U))) {
		last_day++;
	}
	return IN_RANGE(value->tm_mday, 1, last_day);
}

int kfsw_wallclock_get(int64_t *seconds)
{
	struct rtc_time value;
	int result;

	if (seconds == NULL) {
		return -EINVAL;
	}
	if (!device_is_ready(rtc_device)) {
		return -ENOTSUP;
	}

	result = rtc_get_time(rtc_device, &value);
	if (result != 0) {
		/* -ENODATA means the RTC runs but was never set. */
		return result;
	}

	if (!valid_calendar(&value)) {
		return -ERANGE;
	}
	*seconds = timeutil_timegm64(rtc_time_to_tm(&value));
	return 0;
}

int kfsw_wallclock_set(int64_t seconds)
{
	struct rtc_time value = {0};
	struct tm broken_down;
	time_t as_time;

	if (seconds < 0) {
		return -EINVAL;
	}
	if (!device_is_ready(rtc_device)) {
		return -ENOTSUP;
	}

	if (seconds > SYS_TIME_T_MAX) {
		return -ERANGE;
	}
	as_time = (time_t)seconds;
	if (gmtime_r(&as_time, &broken_down) == NULL) {
		return -EINVAL;
	}
	/* Some libc implementations narrow the year without reporting overflow. */
	if (timeutil_timegm64(&broken_down) != seconds) {
		return -ERANGE;
	}

	value.tm_sec = broken_down.tm_sec;
	value.tm_min = broken_down.tm_min;
	value.tm_hour = broken_down.tm_hour;
	value.tm_mday = broken_down.tm_mday;
	value.tm_mon = broken_down.tm_mon;
	value.tm_year = broken_down.tm_year;
	value.tm_wday = broken_down.tm_wday;
	value.tm_yday = broken_down.tm_yday;
	value.tm_isdst = -1;
	value.tm_nsec = 0;

	return rtc_set_time(rtc_device, &value);
}

#else /* no wall clock in this composition */

bool kfsw_wallclock_is_present(void)
{
	return false;
}

int kfsw_wallclock_get(int64_t *seconds)
{
	ARG_UNUSED(seconds);
	return -ENOTSUP;
}

int kfsw_wallclock_set(int64_t seconds)
{
	ARG_UNUSED(seconds);
	return -ENOTSUP;
}

#endif
