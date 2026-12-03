# Code commun aux applications (et plus tard au bootloader MCUboot).

set(CMSIS_DEVICE_DIR ${THIRD_PARTY_DIR}/stm32h7/cmsis_device_h7)
set(CMSIS_CORE_DIR   ${THIRD_PARTY_DIR}/stm32h7/cmsis_core)
set(HAL_DIR          ${THIRD_PARTY_DIR}/stm32h7/stm32h7xx_hal_driver)

# --- Définitions et chemins d'inclusion communs à tout le code Cortex-M7 -------
add_library(stm32h757_cm7 INTERFACE)
target_compile_definitions(stm32h757_cm7 INTERFACE
    STM32H757xx
    CORE_CM7                    # code destiné au Cortex-M7
    USE_HAL_DRIVER
    USE_PWR_DIRECT_SMPS_SUPPLY  # alimentation "direct SMPS" de la STM32H757I-EVAL
)
target_include_directories(stm32h757_cm7 INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/hal_conf
    ${CMAKE_CURRENT_SOURCE_DIR}/board
    ${CMSIS_DEVICE_DIR}/Include
    ${CMSIS_CORE_DIR}/Include
    ${HAL_DIR}/Inc
)

# --- HAL STM32H7 : uniquement les modules utilisés -----------------------------
add_library(stm32h7_hal STATIC
    ${HAL_DIR}/Src/stm32h7xx_hal.c
    ${HAL_DIR}/Src/stm32h7xx_hal_cortex.c
    ${HAL_DIR}/Src/stm32h7xx_hal_rcc.c
    ${HAL_DIR}/Src/stm32h7xx_hal_rcc_ex.c
    ${HAL_DIR}/Src/stm32h7xx_hal_pwr.c
    ${HAL_DIR}/Src/stm32h7xx_hal_pwr_ex.c
    ${HAL_DIR}/Src/stm32h7xx_hal_gpio.c
    ${HAL_DIR}/Src/stm32h7xx_hal_flash.c
    ${HAL_DIR}/Src/stm32h7xx_hal_flash_ex.c
    ${HAL_DIR}/Src/stm32h7xx_hal_hcd.c
    ${HAL_DIR}/Src/stm32h7xx_ll_usb.c
    ${HAL_DIR}/Src/stm32h7xx_hal_uart.c
    ${HAL_DIR}/Src/stm32h7xx_hal_uart_ex.c
    ${HAL_DIR}/Src/stm32h7xx_hal_dma.c
    ${HAL_DIR}/Src/stm32h7xx_hal_dma_ex.c
    ${HAL_DIR}/Src/stm32h7xx_hal_adc.c
    ${HAL_DIR}/Src/stm32h7xx_hal_adc_ex.c
    ${HAL_DIR}/Src/stm32h7xx_hal_i2c.c
    ${HAL_DIR}/Src/stm32h7xx_hal_sai.c
    ${HAL_DIR}/Src/stm32h7xx_hal_sdram.c
    ${HAL_DIR}/Src/stm32h7xx_ll_fmc.c
    ${HAL_DIR}/Src/stm32h7xx_hal_mdma.c
    ${HAL_DIR}/Src/stm32h7xx_hal_dsi.c
    ${HAL_DIR}/Src/stm32h7xx_hal_ltdc.c
    ${HAL_DIR}/Src/stm32h7xx_hal_ltdc_ex.c
    ${HAL_DIR}/Src/stm32h7xx_hal_sd.c
    ${HAL_DIR}/Src/stm32h7xx_hal_sd_ex.c
    ${HAL_DIR}/Src/stm32h7xx_ll_sdmmc.c
)
target_link_libraries(stm32h7_hal PUBLIC stm32h757_cm7)
# Le code ST n'est pas le nôtre : on n'affiche pas ses avertissements
target_compile_options(stm32h7_hal PRIVATE -w)

# --- Carte : démarrage, horloge, alimentation, LEDs ---------------------------
# Bibliothèque OBJECT : tous les objets sont liés, y compris la table des vecteurs.
add_library(board OBJECT
    ${CMSIS_DEVICE_DIR}/Source/Templates/gcc/startup_stm32h757xx.s
    ${CMSIS_DEVICE_DIR}/Source/Templates/system_stm32h7xx_dualcore_boot_cm4_cm7.c
    board/board.c
    board/stm32h7xx_it.c
    board/update_request.c
)
target_link_libraries(board PUBLIC stm32h7_hal)

# --- Console série (USART1 -> port COM du ST-LINK) ------------------------------
add_library(console STATIC board/console.c)
target_link_libraries(console PUBLIC stm32h7_hal)

# --- LEDs LD1 à LD4 (application) -------------------------------------------------
add_library(leds STATIC board/leds.c)
target_link_libraries(leds PUBLIC stm32h7_hal)

# --- Bus I2C1 (joystick, codec audio, tactile) --------------------------------------------
add_library(i2c_bus STATIC board/i2c_bus.c)
target_link_libraries(i2c_bus PUBLIC stm32h7_hal)

# --- Joystick (MFX sur I2C1) -----------------------------------------------------
add_library(joystick STATIC board/joystick.c)
target_link_libraries(joystick PUBLIC i2c_bus)

# --- Carte microSD (SDMMC1, détection par le MFX) ------------------------------------
add_library(sd STATIC board/sd.c)
target_link_libraries(sd PUBLIC joystick)

# --- Dalle tactile de l'écran (I2C1) ---------------------------------------------
add_library(touch STATIC board/touch.c)
target_link_libraries(touch PUBLIC i2c_bus)

# --- Codec audio (commande par I2C1) ---------------------------------------------
add_library(audio_codec STATIC board/audio_codec.c)
target_link_libraries(audio_codec PUBLIC i2c_bus)

# --- Sortie audio (SAI1 + DMA1) --------------------------------------------------
add_library(audio_out STATIC board/audio_out.c)
target_link_libraries(audio_out PUBLIC stm32h7_hal)

# --- SDRAM externe (FMC) ---------------------------------------------------------
add_library(sdram STATIC board/sdram.c)
target_link_libraries(sdram PUBLIC stm32h7_hal)

# --- Écran (DSI, LTDC, puce OTM8009A) ----------------------------------------------
set(OTM8009A_DIR ${THIRD_PARTY_DIR}/stm32h7/stm32_otm8009a)
add_library(otm8009a STATIC ${OTM8009A_DIR}/otm8009a.c ${OTM8009A_DIR}/otm8009a_reg.c)
target_include_directories(otm8009a PUBLIC ${OTM8009A_DIR})
target_link_libraries(otm8009a PUBLIC stm32h757_cm7)
target_compile_options(otm8009a PRIVATE -w)
add_library(lcd STATIC board/lcd.c)
target_link_libraries(lcd PUBLIC sdram otm8009a)

# --- Clé USB : USB hôte (CN14, haute vitesse ULPI) + FatFs en lecture seule ------
set(USBH_DIR  ${THIRD_PARTY_DIR}/stm32h7/stm32_mw_usb_host)
set(FATFS_DIR ${THIRD_PARTY_DIR}/stm32h7/stm32_mw_fatfs/source)
add_library(usb_disk STATIC
    usb/usb_disk.c
    usb/usbh_conf.c
    ${USBH_DIR}/Core/Src/usbh_core.c
    ${USBH_DIR}/Core/Src/usbh_ctlreq.c
    ${USBH_DIR}/Core/Src/usbh_ioreq.c
    ${USBH_DIR}/Core/Src/usbh_pipes.c
    ${USBH_DIR}/Class/MSC/Src/usbh_msc.c
    ${USBH_DIR}/Class/MSC/Src/usbh_msc_bot.c
    ${USBH_DIR}/Class/MSC/Src/usbh_msc_scsi.c
    ${FATFS_DIR}/ff.c
    ${FATFS_DIR}/diskio.c
    ${FATFS_DIR}/ff_gen_drv.c
    ${FATFS_DIR}/drivers/usb_host/usbh_diskio.c
)
target_include_directories(usb_disk PUBLIC
    usb
    ${USBH_DIR}/Core/Inc
    ${USBH_DIR}/Class/MSC/Inc
    ${FATFS_DIR}
    ${FATFS_DIR}/drivers/usb_host
)
target_link_libraries(usb_disk PUBLIC stm32h7_hal)

set(BOARD_LINKER_TEMPLATE ${CMAKE_CURRENT_SOURCE_DIR}/linker/stm32h757_cm7.ld.in PARENT_SCOPE)
