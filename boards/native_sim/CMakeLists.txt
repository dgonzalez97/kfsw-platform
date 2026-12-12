if(CONFIG_KFSW_PLATFORM_NATIVE_RANDOM)
    target_sources(native_simulator INTERFACE ${CMAKE_CURRENT_LIST_DIR}/random.c)
    # The native_sim make runner reads compile options, not include directories.
    target_compile_options(native_simulator INTERFACE "-I${CMAKE_CURRENT_LIST_DIR}/../../include")
endif()
