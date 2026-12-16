# PicoHarbor for the ClockworkPi PicoCalc (Raspberry Pi Pico 2 / Pico 2 W).
#   mkdir build && cd build
#   cmake .. -DPICO_SDK_PATH=/path/to/pico-sdk
#   make -j            -> build/picoharbor.uf2
cmake_minimum_required(VERSION 3.13)

if(NOT DEFINED PICO_BOARD)
  set(PICO_BOARD pico2)
endif()

include(pico_sdk_import.cmake)
project(picoharbor C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

# one version for the game, the menu and the dist/ file names: bump VERSION per release
file(STRINGS ${CMAKE_CURRENT_LIST_DIR}/VERSION PICOHARBOR_VERSION LIMIT_COUNT 1)
add_compile_definitions(PICOHARBOR_VERSION="${PICOHARBOR_VERSION}")

file(GLOB GAME_SRC ${CMAKE_CURRENT_LIST_DIR}/src/*.c)
set(PICO_SRC platform/picocalc/main.c platform/picocalc/sd_spi.c platform/picocalc/diskio.c
             third_party/fatfs/ff.c third_party/fatfs/ffunicode.c)
set(PICO_LIBS pico_stdlib hardware_clocks hardware_watchdog hardware_spi hardware_i2c hardware_pwm hardware_vreg)
add_executable(picoharbor ${GAME_SRC} ${PICO_SRC})
target_include_directories(picoharbor PRIVATE src platform/picocalc third_party/fatfs)
target_compile_options(picoharbor PRIVATE -O2 -Wall -Wno-unused-parameter -Wno-format-truncation)
target_link_libraries(picoharbor ${PICO_LIBS})
# newlib's printf: saves need exact number formatting (%g with 9-17 digits)
pico_set_printf_implementation(picoharbor compiler)
# saving goes save_game -> snprintf(%g) -> FatFs -> SD: give it room
target_compile_definitions(picoharbor PRIVATE PICO_STACK_SIZE=0x1000)
pico_enable_stdio_usb(picoharbor 0)
pico_enable_stdio_uart(picoharbor 0)
# fail the build, not the device, when static RAM squeezes the heap
target_link_options(picoharbor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/platform/picocalc/heap_check.ld)
pico_add_extra_outputs(picoharbor)

# Hardware check: blinks the LED, cycles screen colours, echoes key codes.
add_executable(picoharbor_diag ${GAME_SRC} ${PICO_SRC})
target_include_directories(picoharbor_diag PRIVATE src platform/picocalc third_party/fatfs)
target_compile_definitions(picoharbor_diag PRIVATE PICOHARBOR_DIAG=1)
target_compile_options(picoharbor_diag PRIVATE -O2 -Wno-unused-parameter -Wno-format-truncation -Wno-unused-function)
target_link_libraries(picoharbor_diag ${PICO_LIBS})
pico_set_printf_implementation(picoharbor_diag compiler)
target_compile_definitions(picoharbor_diag PRIVATE PICO_STACK_SIZE=0x1000)
pico_enable_stdio_usb(picoharbor_diag 0)
pico_enable_stdio_uart(picoharbor_diag 0)
target_link_options(picoharbor_diag PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/platform/picocalc/heap_check.ld)
pico_add_extra_outputs(picoharbor_diag)

# copy the firmware to dist/ with the version in its name
foreach(t picoharbor picoharbor_diag)
  add_custom_command(TARGET ${t} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_SOURCE_DIR}/dist
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_BINARY_DIR}/${t}.uf2
            ${CMAKE_CURRENT_SOURCE_DIR}/dist/${t}-v${PICOHARBOR_VERSION}.uf2)
endforeach()
