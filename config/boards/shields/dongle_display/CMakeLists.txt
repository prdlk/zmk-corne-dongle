if(CONFIG_ZMK_DISPLAY AND CONFIG_ZMK_DISPLAY_STATUS_SCREEN_CUSTOM AND ((NOT CONFIG_ZMK_SPLIT) OR CONFIG_ZMK_SPLIT_ROLE_CENTRAL))
    zephyr_library()
    zephyr_library_include_directories(${CMAKE_SOURCE_DIR}/include)
    zephyr_library_sources(
        custom_status_screen.c
        widgets/screen_view.c
        widgets/clock_font_28.c
        widgets/battery_status.c
        widgets/link_status.c
        widgets/layer_status.c
    )
    if(CONFIG_ZMK_DONGLE_DISPLAY_HOST_SYNC)
        zephyr_library_sources(widgets/host_sync.c)
    endif()
    zephyr_library_sources_ifdef(CONFIG_CORNE_FIDO2 widgets/fido_prompt.c)
endif()
