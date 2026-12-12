# Set the minimum version of CMake that can be used
cmake_minimum_required(VERSION 3.20)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)
set(CMAKE_C_COMPILER_FORCED TRUE)
set(CMAKE_CXX_COMPILER_FORCED TRUE)

# Set target definition variables required by the toolchain file
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/target.cmake)

# Set the toolchain file for cross-compilation
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/gcc-arm-none-eabi.cmake)

# Project definition
project(proyecto)

# Enable CMake support for ASM and C/CPP languages
enable_language(C ASM)

set(PROJECT_NAME proyecto)

# RUTA AL PAQUETE DE FIRMWARE STM32Cube (AJUSTAR SI CAMBIA LA VERSION)
set(CMSIS_ROOT "$ENV{HOME}/STM32Cube/Repository/STM32Cube_FW_F4_V1.28.0")

# Create an executable object type
add_executable(${PROJECT_NAME})

# Include additional CMake files for flags, components, and files
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/flags.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/components.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/files.cmake)

# Add sources to executable/library
target_sources(${PROJECT_NAME} PRIVATE
  # ARCHIVOS DEL PROYECTO (main.c, startup, syscall.c Y sysmem.c YA ESTAN
  # EN cmake/files.cmake — NO SE REPITEN AQUI)
  ${CMAKE_SOURCE_DIR}/Core/Src/stm32f4xx_it.c
  ${CMAKE_SOURCE_DIR}/Core/Src/system_stm32f4xx.c

  # DRIVERS HAL — UNA LINEA POR CADA ARCHIVO COPIADO
  ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal.c
  ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc.c
  ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_gpio.c
  ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_tim.c
  ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_tim_ex.c
  ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_dma.c
  ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_cortex.c
  ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash.c
  ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr.c
  ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_uart.c
  ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_adc.c
  ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_adc_ex.c

  # I2C: TODAVIA NO ESTA COPIADO EN Drivers/, SE COMPILA DIRECTO DESDE EL PAQUETE.
  # SI LO COPIO A Drivers/STM32F4xx_HAL_Driver/Src, CAMBIO ${CMSIS_ROOT} POR ${CMAKE_SOURCE_DIR}
  ${CMSIS_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_i2c.c
  ${CMSIS_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_i2c_ex.c
)

# ---- Selector de aplicacion ---------------------------------------------------
# Un main.c fijo, varias aplicaciones: APP decide cual app.c se compila.
# PRUEBAS UNA POR UNA: scan -> lcd -> rtc -> teclado -> temperatura -> llama -> lluvia -> luz -> servo, Y EL PROGRAMA COMPLETO: casa.
set(APP "llama" CACHE STRING "Application to build")
set_property(CACHE APP PROPERTY STRINGS scan lcd rtc teclado temperatura llama lluvia luz servo casa)

set(APP_DIR_scan     ${CMAKE_SOURCE_DIR}/Core/app_0_scan)
set(APP_DIR_lcd      ${CMAKE_SOURCE_DIR}/Core/app_1_lcd)
set(APP_DIR_rtc      ${CMAKE_SOURCE_DIR}/Core/app_2_rtc)
set(APP_DIR_teclado  ${CMAKE_SOURCE_DIR}/Core/app_3_teclado)
set(APP_DIR_temperatura ${CMAKE_SOURCE_DIR}/Core/app_4_temperatura)
set(APP_DIR_llama    ${CMAKE_SOURCE_DIR}/Core/app_5_llama)
set(APP_DIR_lluvia   ${CMAKE_SOURCE_DIR}/Core/app_6_lluvia)
set(APP_DIR_luz      ${CMAKE_SOURCE_DIR}/Core/app_7_luz)
set(APP_DIR_servo    ${CMAKE_SOURCE_DIR}/Core/app_8_servo)
set(APP_DIR_casa     ${CMAKE_SOURCE_DIR}/Core/app_9_casa)

if(NOT DEFINED APP_DIR_${APP})
  message(FATAL_ERROR "Unknown APP='${APP}': there is no APP_DIR_${APP} line in CMakeLists.txt")
endif()

target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_SOURCE_DIR}/Core/common)
# TODOS LOS .c DE LA CARPETA DE LA ETAPA
file(GLOB APP_SOURCES ${APP_DIR_${APP}}/*.c)
target_sources(${PROJECT_NAME} PRIVATE ${APP_SOURCES})
target_include_directories(${PROJECT_NAME} PRIVATE ${APP_DIR_${APP}})
message(STATUS ">>> Building APP = ${APP}")

# ---- Modulos comunes (los usan todas las etapas) ------------------------------
target_sources(${PROJECT_NAME} PRIVATE
  ${CMAKE_SOURCE_DIR}/Core/common/system.c
  ${CMAKE_SOURCE_DIR}/Core/common/heartbeat.c
  ${CMAKE_SOURCE_DIR}/Core/common/serial.c
  ${CMAKE_SOURCE_DIR}/Core/common/i2c_bus.c
  ${CMAKE_SOURCE_DIR}/Core/common/lcd.c
  ${CMAKE_SOURCE_DIR}/Core/common/rtc.c
  ${CMAKE_SOURCE_DIR}/Core/common/keypad.c
  ${CMAKE_SOURCE_DIR}/Core/common/lm35.c
  ${CMAKE_SOURCE_DIR}/Core/common/sensors.c
  ${CMAKE_SOURCE_DIR}/Core/common/alarm.c
  ${CMAKE_SOURCE_DIR}/Core/common/leds.c
  ${CMAKE_SOURCE_DIR}/Core/common/servo.c
)

# Add include directories
target_include_directories(${PROJECT_NAME} PRIVATE
  ${CMAKE_SOURCE_DIR}/Core/Inc                                   # stm32f4xx_hal_conf.h
  ${CMSIS_ROOT}/Drivers/STM32F4xx_HAL_Driver/Inc           # HEADERS HAL
  ${CMSIS_ROOT}/Drivers/CMSIS/Core/Include                 # core_cm4.h
  ${CMSIS_ROOT}/Drivers/CMSIS/Device/ST/STM32F4xx/Include  # stm32f4xx.h
)

# Compiler options
target_compile_options(${PROJECT_NAME} PRIVATE
  # User defined compiler options
)

# Add additional defined symbols
target_compile_definitions(${PROJECT_NAME} PRIVATE
  STM32F411xE
)

# Linker options
target_link_options(${PROJECT_NAME} PRIVATE
  # User defined linker options
)

# Add additional linker search directories
target_link_directories(${PROJECT_NAME} PRIVATE
  # Add additional linker search directories here
)

# Add additional linker libraries
target_link_libraries(${PROJECT_NAME} PRIVATE
  # Add additional linker libraries here
)
