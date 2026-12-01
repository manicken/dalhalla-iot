idf_component_register(
    SRCS "rc_main.cpp" "rc_config.cpp" "rc_net.cpp" "rc_update.cpp" "rc_http.cpp" "rc_espota.cpp" "rc_migrate.cpp"
    INCLUDE_DIRS "."
    REQUIRES esp_wifi esp_netif esp_event nvs_flash esp_http_server app_update esp_partition spi_flash
             esp_eth esp_driver_spi esp_driver_gpio esp_timer lwip bootloader_support
)

# The partition table of this build (the recovery layout) embedded in the app, made from the same CSV with the
# same tool as the flashed one: rc_migrate.cpp writes it over an old two-OTA table (OTA migration, no serial).
idf_build_get_property(python PYTHON)
idf_build_get_property(idf_path IDF_PATH)
idf_build_get_property(project_dir PROJECT_DIR)
get_filename_component(rc_pt_csv "${CONFIG_PARTITION_TABLE_FILENAME}" ABSOLUTE BASE_DIR "${project_dir}")
set(rc_pt_bin "${CMAKE_CURRENT_BINARY_DIR}/rc_ptable.bin")
set(rc_pt_opts "")
if(NOT CONFIG_PARTITION_TABLE_MD5)
    list(APPEND rc_pt_opts --disable-md5sum)
endif()
if(CONFIG_ESPTOOLPY_FLASHSIZE)
    list(APPEND rc_pt_opts --flash-size ${CONFIG_ESPTOOLPY_FLASHSIZE})
endif()
add_custom_command(OUTPUT "${rc_pt_bin}"
    COMMAND ${python} "${idf_path}/components/partition_table/gen_esp32part.py" -q
            --offset ${CONFIG_PARTITION_TABLE_OFFSET} ${rc_pt_opts} "${rc_pt_csv}" "${rc_pt_bin}"
    DEPENDS "${rc_pt_csv}"
    VERBATIM)
add_custom_target(rc_ptable DEPENDS "${rc_pt_bin}")
add_dependencies(${COMPONENT_LIB} rc_ptable)
target_add_binary_data(${COMPONENT_LIB} "${rc_pt_bin}" BINARY)
