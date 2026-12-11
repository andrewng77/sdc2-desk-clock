# DeskClock: stage 1's safety net (main.c) + upstream firmware (src/ + lib/model, compiled unmodified by path) on the
# sim/shim headers, with ESP-IDF backends (*_idf.cpp) for display, platform, web. Wi-Fi credentials come at run time
# from the stock firmware's NVS (rt/secrets.h hands them to upstream); an optional gitignored main/secrets.h (WIFI_SSID /
# WIFI_PASS) is a developer fallback only (DC_DEV_SECRETS), so a build without it carries no credentials.
# Upstream is never edited: port/patches/*.patch are applied to a copy in build/up (same script, same result as the simulator).
set(UP ${CMAKE_CURRENT_LIST_DIR}/../build/up)
set(SIM ${CMAKE_CURRENT_LIST_DIR}/../../sim)
set(WX ${CMAKE_CURRENT_LIST_DIR}/../weather)
set(SL ${CMAKE_CURRENT_LIST_DIR}/../slide)
set(TP ${CMAKE_CURRENT_LIST_DIR}/../third_party)
file(GLOB SLIDE_SRC ${SL}/*.cpp)
file(GLOB PATCHES ${CMAKE_CURRENT_LIST_DIR}/../patches/*.patch)
file(GLOB SGFILES ${CMAKE_CURRENT_LIST_DIR}/../sg/* ${CMAKE_CURRENT_LIST_DIR}/../../holidays/sg/*.csv ${CMAKE_CURRENT_LIST_DIR}/../../holidays/gen_table.py)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${SGFILES} ${PATCHES} ${CMAKE_CURRENT_LIST_DIR}/../patches/apply.sh)
execute_process(COMMAND ${CMAKE_CURRENT_LIST_DIR}/../patches/apply.sh ${UP} RESULT_VARIABLE PATCH_RC)
if(NOT PATCH_RC EQUAL 0)
    message(FATAL_ERROR "port/patches/apply.sh failed")
endif()
file(GLOB UP_SRC ${UP}/src/*.cpp ${UP}/lib/model/*.cpp)
# portal.cpp and wifisetup.cpp are replaced by sim/shim/setup_stubs.cpp (no setup portal, no QR code)
list(FILTER UP_SRC EXCLUDE REGEX "/(portal|wifisetup)\\.cpp$")
idf_component_register(
    SRCS "main.c" "safety_core.c" "dc_pure.cpp" "port_main.cpp" "platform_idf.cpp" "tft_idf.cpp" "web_idf.cpp" "slide_part_idf.cpp"
         ${SIM}/shim/tft_core.cpp ${SIM}/shim/setup_stubs.cpp ${SIM}/shim/HttpClient.cpp ${WX}/forecast.cpp ${SLIDE_SRC} ${TP}/littlefs/lfs.c ${TP}/littlefs/lfs_util.c ${TP}/tjpgd/tjpgd.c ${TP}/AnimatedGIF/AnimatedGIF.cpp ${UP_SRC}
    INCLUDE_DIRS "rt" "." ${SIM}/shim ${WX} ${SL} ${TP}/littlefs ${TP}/tjpgd ${TP}/AnimatedGIF ${UP}/src ${UP}/lib/model ${UP}/include ${SIM}/third_party/ArduinoJson
    PRIV_REQUIRES esp_lcd esp_driver_spi esp_driver_ledc esp_driver_gpio esp_wifi esp_netif esp_event esp_http_server esp_timer app_update spi_flash esp_partition esp_system nvs_flash lwip esp_app_format esp_hw_support heap)
target_compile_definitions(${COMPONENT_LIB} PRIVATE ARDUINO=10607 SMOOTH_FONT=1 DESKCLOCK_IDF=1 "FW_VERSION=\"0.12\"")
# stage 2c slideshow: vendored littlefs (read-only: LFS_READONLY compiles every write/format/remove path out; no malloc), tjpgd and
# AnimatedGIF from port/third_party, compiled without warnings like upstream (-fwrapv: corrupt JPEG data may overflow its IDCT arithmetic)
set_source_files_properties(${TP}/littlefs/lfs.c ${TP}/littlefs/lfs_util.c PROPERTIES COMPILE_OPTIONS "-w"
    COMPILE_DEFINITIONS "LFS_READONLY;LFS_NO_MALLOC;LFS_NO_ASSERT;LFS_NO_DEBUG;LFS_NO_WARN;LFS_NO_ERROR")
set_source_files_properties(${TP}/tjpgd/tjpgd.c PROPERTIES COMPILE_OPTIONS "-w;-fwrapv")
set_source_files_properties(${TP}/AnimatedGIF/AnimatedGIF.cpp PROPERTIES COMPILE_OPTIONS "-w")
# upstream is compiled as-is (its own warnings are its business); store.cpp casts &_FS_start to uint32_t
set_source_files_properties(${UP_SRC} PROPERTIES COMPILE_OPTIONS "-w;-fpermissive")
# Release vs developer build (README "Build a release"). DC_DEV_BUILD adds /safety/flash (reads any flash range, token required);
# a gitignored main/secrets.h implies it. DC_RELEASE (-DDC_RELEASE=ON) makes the configure FAIL if either is present, and
# main.c / rt/secrets.h #error as well, so a release image can contain neither the flash reader nor Wi-Fi credentials.
option(DC_DEV_BUILD "developer build: adds /safety/flash" OFF)
option(DC_RELEASE "release build: refuse main/secrets.h and DC_DEV_BUILD" OFF)
if(EXISTS ${CMAKE_CURRENT_LIST_DIR}/secrets.h)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE DC_DEV_SECRETS=1)
    set(DC_DEV_BUILD ON)
endif()
if(DC_RELEASE AND DC_DEV_BUILD)
    message(FATAL_ERROR "DC_RELEASE: refusing to build a release with main/secrets.h present or -DDC_DEV_BUILD=ON")
endif()
if(DC_DEV_BUILD)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE DC_DEV_BUILD=1)
endif()
if(DC_RELEASE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE DC_RELEASE=1)
endif()
target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17>)
# flash layout symbols store.cpp reads (stock 4M2M map: data area 0x200000..0x3FA000; only the numbers matter, no code
# is ever read there: store.cpp subtracts 0x40200000 and ESP.flash* is NVS-backed)
# every setenv("TZ", ...) goes through __wrap_setenv (platform_idf.cpp: quoted-name rewrite for newlib)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=setenv" "-Wl,--defsym=_FS_start=0x40400000" "-Wl,--defsym=_FS_end=0x405FA000" "-Wl,--defsym=_FS_block=0x1000" "-Wl,--defsym=_FS_page=0x100")
