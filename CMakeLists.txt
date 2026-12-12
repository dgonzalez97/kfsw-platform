add_library(kfsw_platform STATIC
    src/boot_choice.c
    src/hardware.c
    src/reset.c
    src/time.c
    src/wallclock.c
)

target_sources_ifdef(CONFIG_KFSW_STORAGE kfsw_platform PRIVATE
    src/storage.c
)

target_sources_ifdef(CONFIG_KFSW_WATCHDOG kfsw_platform PRIVATE
    src/watchdog.c
)

if(CONFIG_KFSW_LASTWORDS)
    target_sources(kfsw_platform PRIVATE src/lastwords.c)

    if(NOT CONFIG_KFSW_LASTWORDS_NUCLEO_L496ZG)
        target_sources(kfsw_platform PRIVATE src/lastwords_nosupply.c)
    endif()
endif()

add_library(kfsw::platform ALIAS kfsw_platform)

target_sources_ifdef(CONFIG_KFSW_BOOT_STORE kfsw_platform PRIVATE src/boot_store.c)

target_include_directories(kfsw_platform
    PUBLIC
        ${CMAKE_CURRENT_LIST_DIR}/include
)

target_link_libraries(kfsw_platform
    PUBLIC
        zephyr_generated_headers
        zephyr_interface
    PRIVATE
        kernel
)

target_link_libraries_ifdef(CONFIG_KFSW_STORAGE kfsw_platform PUBLIC
    FS
)

target_sources_ifdef(CONFIG_KFSW_SEMIHOST kfsw_platform PRIVATE
    src/semihost.c
    src/semihost_target.c
)

target_sources_ifdef(CONFIG_KFSW_STORAGE_ZMS kfsw_platform PRIVATE src/storage_zms.c)

target_sources_ifdef(CONFIG_KFSW_STORAGE_ZMS_DISK kfsw_platform PRIVATE
    src/storage_zms_disk.c
)

if(CONFIG_KFSW_MCUBOOT_HOOK)
    zephyr_library_named(kfsw_mcuboot_hook)
    zephyr_library_sources(src/mcuboot_hook.c)
    zephyr_library_include_directories(${ZEPHYR_MCUBOOT_MODULE_DIR}/boot/bootutil/src)
    zephyr_library_link_libraries(MCUBOOT_BOOTUTIL kfsw::platform)
endif()

add_subdirectory(boards/nucleo_l496zg)
add_subdirectory(boards/native_sim)

if(CONFIG_KFSW_PLATFORM_RANDOM AND NOT CONFIG_KFSW_PLATFORM_NATIVE_RANDOM)
    target_sources(kfsw_platform PRIVATE src/random.c)
endif()

target_sources_ifdef(CONFIG_KFSW_SENSOR_WORKQUEUE kfsw_platform PRIVATE src/sensor_workqueue.c)
