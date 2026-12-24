cmake_minimum_required(VERSION 3.22)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Release")
endif()

set(CMAKE_PROJECT_NAME FF-PowerMeter)
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

project(${CMAKE_PROJECT_NAME})
message("Build type: " ${CMAKE_BUILD_TYPE})

enable_language(C ASM)

# --- Shared definitions and CMSIS include paths ---
set(F1_CMSIS_INCS
    ${CMAKE_CURRENT_SOURCE_DIR}/Drivers/CMSIS/Device/ST/STM32F1xx/Include
    ${CMAKE_CURRENT_SOURCE_DIR}/Drivers/CMSIS/Include
    ${CMAKE_CURRENT_SOURCE_DIR}/Common/Inc
)

# ==============================================================================
# 1. Bootloader target (4 KB @ 0x08000000)
# ==============================================================================
add_executable(bootloader
    Bootloader/Src/startup_bl.s
    Bootloader/Src/bl_main.c
    Bootloader/Src/bl_ota.c
    Common/Src/fw_crc.c
)
target_include_directories(bootloader PRIVATE
    ${F1_CMSIS_INCS}
    ${CMAKE_CURRENT_SOURCE_DIR}/Bootloader/Inc
)
target_compile_definitions(bootloader PRIVATE
    STM32F103xB
)
target_link_options(bootloader PRIVATE
    -T${CMAKE_CURRENT_SOURCE_DIR}/linker/STM32F103C8_BL.ld
    -Wl,-Map=${CMAKE_BINARY_DIR}/bootloader.map
    -Wl,--print-memory-usage
)

add_custom_command(TARGET bootloader POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary bootloader.elf bootloader.bin
    COMMAND ${CMAKE_SIZE} bootloader.elf
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Generating bootloader.bin"
)

# ==============================================================================
# 2. Application target (60 KB @ 0x08001000)
# ==============================================================================
set(HAL_SRCS
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_cortex.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_dma.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_exti.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_flash.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_flash_ex.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_gpio.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_gpio_ex.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_i2c.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_pcd.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_pcd_ex.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_pwr.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_rcc.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_rcc_ex.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_spi.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_tim.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_tim_ex.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_ll_usb.c
)

set(APP_SRCS
    App/Src/buzzer.c
    App/Src/w25q80.c
    App/Src/config_store.c
    App/Src/hist_logger.c
    App/Src/ina226.c
    App/Src/key_input.c
    App/Src/lm75bd.c
    App/Src/meter_engine.c
    App/Src/st7789.c
    App/Src/ui_boot.c
    App/Src/ui_boot_logos.c
    App/Src/ui_fonts.c
    App/Src/ui_frme.c
    App/Src/usb_proto.c
    App/Src/usbd_conf.c
    App/Src/usbd_desc.c
    App/Src/usbd_cdc_if.c
    Common/Src/fw_crc.c
    Middlewares/ST/STM32_USB_Device_Library/Core/Src/usbd_core.c
    Middlewares/ST/STM32_USB_Device_Library/Core/Src/usbd_ctlreq.c
    Middlewares/ST/STM32_USB_Device_Library/Core/Src/usbd_ioreq.c
    Middlewares/ST/STM32_USB_Device_Library/Class/CDC/Src/usbd_cdc.c
)

add_executable(app
    Core/Src/startup_stm32f103xb.s
    Core/Src/main.c
    Core/Src/stm32f1xx_it.c
    Core/Src/stm32f1xx_hal_msp.c
    Core/Src/system_stm32f1xx.c
    Core/Src/syscalls.c
    Core/Src/sysmem.c
    ${APP_SRCS}
    ${HAL_SRCS}
)
target_include_directories(app PRIVATE
    ${F1_CMSIS_INCS}
    ${CMAKE_CURRENT_SOURCE_DIR}/Core/Inc
    ${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F1xx_HAL_Driver/Inc
    ${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F1xx_HAL_Driver/Inc/Legacy
    ${CMAKE_CURRENT_SOURCE_DIR}/App/Inc
    ${CMAKE_CURRENT_SOURCE_DIR}/Middlewares/ST/STM32_USB_Device_Library/Core/Inc
    ${CMAKE_CURRENT_SOURCE_DIR}/Middlewares/ST/STM32_USB_Device_Library/Class/CDC/Inc
)
target_compile_definitions(app PRIVATE
    USE_HAL_DRIVER
    STM32F103xB
    $<$<CONFIG:Debug>:DEBUG>
)
target_link_options(app PRIVATE
    -T${CMAKE_CURRENT_SOURCE_DIR}/linker/STM32F103C8_APP.ld
    -Wl,-Map=${CMAKE_BINARY_DIR}/app.map
    -Wl,--print-memory-usage
)
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)
target_link_libraries(app PRIVATE ${TOOLCHAIN_LINK_LIBRARIES})

add_custom_command(TARGET app POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary app.elf app.bin
    COMMAND ${CMAKE_SIZE} app.elf
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Generating app.bin"
)

# ==============================================================================
# 3. Combined 64 KB Firmware Packer & Size Gate
# ==============================================================================
find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_custom_target(pack_firmware ALL
    DEPENDS bootloader app
    COMMAND ${Python3_EXECUTABLE} ../../tools/pack_firmware.py
        --bl bootloader.bin
        --app app.bin
        --full-out FF-PowerMeter-full.bin
        --ota-out FF-PowerMeter-ota.bin
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Packing and enforcing <= 64 KB size limit"
)
