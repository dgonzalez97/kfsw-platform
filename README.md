# K-FSW Platform

Zephyr setup and board support for K-FSW. Services call Zephyr directly where
no platform setup is needed.

| Part | Contents |
| --- | --- |
| Time | Monotonic time |
| Reset cause | Why the board restarted, read at boot |
| Hardware ID | The chip's unique ID |
| Storage | LittleFS setup and mount |
| Watchdog | Arm, feed and stop feeding |
| Last words | A reset note in retained RAM |
| Boot store | A flash record read before the filesystem mounts |
| MCUboot hook | Spends boot attempts and selects the application or Golden |
| Wall clock | Time from the selected RTC |
| Secure random | Host or Zephyr secure entropy, with unsupported fallback |
| Sensor workqueue | One static queue shared by default sensor consumers |

The parameter tables for these values are in the application, because this
layer sits below the parameter service.

Full documentation is on the [K-FSW site](https://dgonzalez97.github.io/k-fsw/).

## Configuration

Under **K-FSW platform**, configure the boot store separately from the
filesystem. The bootloader reads its record before LittleFS mounts.
The watchdog submenu controls arming and the timeout. The reset note
and supply monitor are under **Leave a note before restarting**.
The sensor queue settings appear when a module selects the shared queue.

## Board implementations

Board or SoC-specific implementations live only in `boards/<board>/`, with
that board's Kconfig and source selection. Generic Zephyr driver adapters stay
in `src/`. Each board backend has a generic fallback for compositions without
that hardware; it reports unsupported operation rather than assuming a match
from the SoC family.

The NUCLEO-L496ZG supply detector is selected there. Other boards use
`kfsw_lastwords_watch_supply()`'s `-ENOTSUP` fallback, even when supply watching
is requested. Retained reset records keep the same format on every target.

## Secure random

Consumers select `CONFIG_KFSW_PLATFORM_RANDOM` and call
`kfsw_platform_random()`. `CONFIG_KFSW_PLATFORM_SECURE_RANDOM` reports whether
the selected composition has a secure backend. Radio crypto rejects a build
without it. The native_sim board backend uses host `getrandom()`, compiled
with host headers. The generic backend uses Zephyr's `sys_csrand_get()` when a
secure source is available, otherwise returns `-ENOTSUP`. Test CSPRNGs and the
native simulator's repeatable entropy driver do not establish that capability.
A failed call may have filled only part of the destination; discard it.

## Sensor scheduling

Sensor modules select `CONFIG_KFSW_SENSOR_WORKQUEUE` by default and submit
their work to `kfsw_sensor_workqueue_get()`. The queue starts once at
`POST_KERNEL`, before application module initialization. It allocates one
static stack only when selected; its defaults are 1536 bytes and priority 5,
controlled by `KFSW_SENSOR_WORKQUEUE_STACK_SIZE` and
`KFSW_SENSOR_WORKQUEUE_PRIORITY`.

A blocked sensor delays other consumers on this queue, while the system queue
remains available to health and watchdog work. Keep hardware I/O outside cache
locks so readers can report invalid or stale data. A module may offer a
module-specific private queue option, default off, when measured latency
requires isolation. Consumers must never stop or drain the shared queue.

## Reset cause

`kfsw_platform_get_reset_cause()` reads the hardware flags and asks the driver
to clear them. The boot service caches the result; use
`kfsw_boot_get_reset_cause()` for later reads. Clearing support depends on the
driver.

## Hardware ID

`kfsw_platform_get_hardware_id()` returns the chip's unique ID as lowercase hex,
so boards running the same image can be told apart.

```text
  STM32L496   203037324d46500c0010001f   96 bits
  Kinetis K64 ffffffff4e454487500a0013   128 bits
  RP2040      5044340578af1b1c            64 bits
```

The width depends on the SoC. A buffer that is too small returns `-ENOSPC`
instead of a truncated ID, and an SoC without an ID returns `-ENOTSUP`. The
boot service reads it once, and the boot marker, shell and board table use that
value.

A ground node reaching three boards over two links, each reporting its ID:

![Three boards reporting their IDs](https://raw.githubusercontent.com/dgonzalez97/k-fsw/develop/docs/media/multi-board-can.gif)

## Boot store

`CONFIG_KFSW_BOOT_STORE` keeps the boot budget and the Golden entry evidence in
one two-page NVS partition, chosen by `kfsw,boot-budget-partition`. With
`CONFIG_KFSW_STORAGE_ZMS` both records live in the shared ZMS store instead,
under IDs `0x10000` and `0x10002`. MCUboot and the application use the same
records, and neither needs a mounted filesystem.

Budget ID 1 retains its eight-byte format: magic, version, remaining attempts,
maximum and CRC32. A read returns the newest valid record, looking back at most
`CONFIG_KFSW_BOOT_STORE_HISTORY_MAX` entries. It returns `-EBADMSG` when every
kept record is damaged; the budget service then restarts the count from its
compiled maximum.

Entry ID 3 is ten bytes: `'G'`, version `2`, last image, reason, a
little-endian count of entries to Golden and the CRC32 of the first six bytes.
ID 2 held the guard of the earlier copy-based recovery and stays reserved.

Mount failures, including `-EDEADLK` and `-ESPIPE`, are returned without
formatting. Both records remain unavailable until authorized repair.
Automatic erasure would lose the boot history, so
`CONFIG_NVS_INIT_BAD_MEMORY_REGION` is rejected at build time. The partition
must contain two erase pages for NVS compaction. Opening an open store is
idempotent.

## Last words

A reset note in RAM that startup does not clear. The boot service reads it
once on the next boot. A reset can retain an existing note; it does not create
one by itself.

```text
  commanded restart, watchdog, fault, reset button   the note survives
  brown-out                                          depends on how far the voltage fell
  power removed                                      lost
```

A node restarted on command, reporting why afterwards:

![A node restarted, and the note it left](https://raw.githubusercontent.com/dgonzalez97/k-fsw/main/docs/media/reboot-with-a-pin.gif)

Reads check the magic, version and CRC, then clear the note. A missing note
can mean power loss, an interrupted write, or a reset before any note was
written. Check the hardware reset cause too.

Writes never wait for another writer. A nested operation is ignored until the
current one finishes; sequential writes replace the note. Fault severity does
not decide which note is retained.

## Wall clock

`kfsw_wallclock_get()` and `kfsw_wallclock_set()` use the RTC selected by
`kfsw,rtc`. Without one they return `-ENOTSUP`. Retention across reset or power
loss depends on the RTC, board configuration and backup supply.

Use monotonic time for intervals and deadlines. Setting the RTC does not
change those timers.

## Storage

`kfsw_storage_init()`, `kfsw_storage_mount()` and `kfsw_storage_unmount()`
check the backend and mount `/kfsw`. `kfsw_storage_get_info()` reports whether
it is mounted and its capacity. The application chooses the flash partition
with the `kfsw,storage-partition` devicetree property.

Once storage is mounted, services use the Zephyr filesystem API directly.

Mounting uses `FS_MOUNT_FLAG_NO_FORMAT`. A partition that fails to mount is only
formatted when every byte is still erased; otherwise the error is returned and
the data is left alone.

## License

Licensed under [Apache 2.0](LICENSE). Third-party dependencies retain their
own licences.
