# App A (LED rouge rapide) et App B (LED verte lente), à partir de blinky.c.
#
# add_blinky_app(<nom> <led> <demi-période ms> <origine flash> <taille flash>)
# produit <nom>.elf, <nom>.bin, <nom>.hex et <nom>.map dans build/apps/.
function(add_blinky_app name led half_period_ms flash_origin flash_size)
    set(IMAGE_FLASH_ORIGIN ${flash_origin})
    set(IMAGE_FLASH_SIZE   ${flash_size})
    set(linker_script ${CMAKE_CURRENT_BINARY_DIR}/${name}.ld)
    configure_file(${BOARD_LINKER_TEMPLATE} ${linker_script} @ONLY)

    add_executable(${name} blinky.c)
    set_target_properties(${name} PROPERTIES
        SUFFIX ".elf"
        LINK_DEPENDS ${linker_script})
    target_compile_definitions(${name} PRIVATE
        APP_LED=${led}
        APP_HALF_PERIOD_MS=${half_period_ms})
    target_link_libraries(${name} PRIVATE board)
    target_link_options(${name} PRIVATE
        -T${linker_script}
        -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/${name}.map)

    add_custom_command(TARGET ${name} POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${name}> ${CMAKE_CURRENT_BINARY_DIR}/${name}.bin
        COMMAND ${CMAKE_OBJCOPY} -O ihex   $<TARGET_FILE:${name}> ${CMAKE_CURRENT_BINARY_DIR}/${name}.hex
        COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${name}>
        VERBATIM)
endfunction()

# Signe <nom>.bin pour MCUboot : ajoute l'en-tête (1 Ko), l'empreinte SHA-256 et la
# signature ECDSA P-256 avec la clé de développement. Produit :
#   <nom>_signed.bin      : image seule, à programmer au début du slot primaire (0x08020000)
#   <nom>_signed_test.bin : image complétée jusqu'à la taille du slot secondaire (768 Ko),
#                           avec en fin de slot le "magic" qui demande un échange en mode
#                           TEST ; à programmer au début du slot secondaire (0x08100000)
find_program(IMGTOOL imgtool REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(MCUBOOT_KEY ${CMAKE_SOURCE_DIR}/mcuboot/keys/dev-ecdsa-p256.pem)
set(IMGTOOL_SIGN_ARGS
    --key ${MCUBOOT_KEY}
    --header-size 0x400 --pad-header
    --align 32 --max-sectors 8
    --slot-size 0xC0000)

function(sign_for_mcuboot name version)
    add_custom_command(TARGET ${name} POST_BUILD
        COMMAND ${IMGTOOL} sign ${IMGTOOL_SIGN_ARGS} --version ${version}
                ${CMAKE_CURRENT_BINARY_DIR}/${name}.bin
                ${CMAKE_CURRENT_BINARY_DIR}/${name}_signed.bin
        COMMAND ${IMGTOOL} sign ${IMGTOOL_SIGN_ARGS} --version ${version} --pad
                ${CMAKE_CURRENT_BINARY_DIR}/${name}.bin
                ${CMAKE_CURRENT_BINARY_DIR}/${name}_signed_test.bin
        # Version à programmer par ST-LINK : sans les 0xFF de remplissage (voir le script)
        COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/scripts/mcuboot_secondary_hex.py
                ${CMAKE_CURRENT_BINARY_DIR}/${name}_signed_test.bin
                0x08100000
                ${CMAKE_CURRENT_BINARY_DIR}/${name}_secondary_test.hex
        VERBATIM)
endfunction()

# Variante MCUboot : liée après l'en-tête, signée, qui se confirme (sauf "noconfirm") et qui
# demande une mise à jour par clé USB sur appui de WAKEUP.
# Code lié juste après l'en-tête MCUboot : 0x08020000 + 0x400.
# Taille : MCUboot (swap using move) accepte 5 secteurs, 640 Ko : slot secondaire de 6 secteurs
# dont un réservé à la zone de suivi. Moins l'en-tête (1 Ko) et 1 Ko pour la signature.
set(MCUBOOT_APP_SIZE 0x9F800)
function(add_mcuboot_app name led half_period_ms version confirm)
    add_blinky_app(${name} ${led} ${half_period_ms} 0x08020400 ${MCUBOOT_APP_SIZE})
    target_link_libraries(${name} PRIVATE mcuboot_app)
    target_compile_definitions(${name} PRIVATE APP_UPDATE_REQUEST APP_WATCHDOG)
    if(confirm)
        target_compile_definitions(${name} PRIVATE APP_CONFIRM_IMAGE)
    endif()
    sign_for_mcuboot(${name} ${version})
endfunction()

# Étape A1 : applications seules, sans bootloader, au début de la flash (banque 1).
add_blinky_app(app_a_nobl BOARD_LED_RED   100  0x08000000 1024K)
add_blinky_app(app_b_nobl BOARD_LED_GREEN 1000 0x08000000 1024K)

# Étape B : applications derrière MCUboot (voir mcuboot/port/include/flash_layout.h).
add_mcuboot_app(app_a_mcuboot           BOARD_LED_RED   100  1.0.0 ON)
add_mcuboot_app(app_b_mcuboot           BOARD_LED_GREEN 1000 2.0.0 ON)
# App B qui ne se confirme jamais : sert à tester le retour arrière
add_mcuboot_app(app_b_mcuboot_noconfirm BOARD_LED_GREEN 1000 2.0.0 OFF)

# Étape U1 : test du matériel USB (clé sur CN14), sans bootloader, à 0x08000000.
set(IMAGE_FLASH_ORIGIN 0x08000000)
set(IMAGE_FLASH_SIZE   1024K)
configure_file(${BOARD_LINKER_TEMPLATE} ${CMAKE_CURRENT_BINARY_DIR}/usb_probe.ld @ONLY)
add_executable(usb_probe usb_probe.c)
set_target_properties(usb_probe PROPERTIES SUFFIX ".elf" LINK_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/usb_probe.ld)
target_link_libraries(usb_probe PRIVATE board console usb_disk)
target_link_options(usb_probe PRIVATE
    -T${CMAKE_CURRENT_BINARY_DIR}/usb_probe.ld
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/usb_probe.map)
add_custom_command(TARGET usb_probe POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:usb_probe> ${CMAKE_CURRENT_BINARY_DIR}/usb_probe.bin
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:usb_probe>
    VERBATIM)

# Étape U4 : App B de grande taille (~512 Ko de données) pour les tests de retrait de clé
# et de coupure pendant la mise à jour USB (fenêtre de temps plus longue).
add_mcuboot_app(app_b_mcuboot_big BOARD_LED_GREEN 1000 2.1.0 ON)
target_compile_definitions(app_b_mcuboot_big PRIVATE APP_PAD_KB=512)

# Test du chien de garde : App B v3.0.0 qui se bloque avant de se confirmer.
add_mcuboot_app(app_b_mcuboot_hang BOARD_LED_GREEN 1000 3.0.0 ON)
target_compile_definitions(app_b_mcuboot_hang PRIVATE APP_SIMULATE_HANG)

# Étape FreeRTOS : noyau (Cortex-M7, portage r0p1, tas heap_4).
set(FREERTOS_DIR ${THIRD_PARTY_DIR}/FreeRTOS-Kernel)
add_library(freertos STATIC
    ${FREERTOS_DIR}/tasks.c
    ${FREERTOS_DIR}/list.c
    ${FREERTOS_DIR}/queue.c
    ${FREERTOS_DIR}/timers.c
    ${FREERTOS_DIR}/event_groups.c
    ${FREERTOS_DIR}/portable/GCC/ARM_CM7/r0p1/port.c
    ${FREERTOS_DIR}/portable/MemMang/heap_4.c
)
target_include_directories(freertos PUBLIC
    freertos
    ${FREERTOS_DIR}/include
    ${FREERTOS_DIR}/portable/GCC/ARM_CM7/r0p1
)

# LVGL : bibliothèque d'interface graphique, configurée par freertos/lv_conf.h.
set(LVGL_DIR ${THIRD_PARTY_DIR}/lvgl)
file(GLOB_RECURSE LVGL_SOURCES CONFIGURE_DEPENDS ${LVGL_DIR}/src/*.c)
add_library(lvgl STATIC ${LVGL_SOURCES})
target_include_directories(lvgl PUBLIC freertos ${LVGL_DIR})
target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE)
target_link_libraries(lvgl PUBLIC stm32h757_cm7)
target_compile_options(lvgl PRIVATE -w)

# Application FreeRTOS derrière MCUboot, liée et signée comme les applications MCUboot.
# add_freertos_app(<nom> <version> [définitions de variante...])
function(add_freertos_app name version)
    set(IMAGE_FLASH_ORIGIN 0x08020400)
    set(IMAGE_FLASH_SIZE   ${MCUBOOT_APP_SIZE})
    set(linker_script ${CMAKE_CURRENT_BINARY_DIR}/${name}.ld)
    configure_file(${BOARD_LINKER_TEMPLATE} ${linker_script} @ONLY)

    add_executable(${name} freertos/main.c freertos/model.c freertos/controller.c freertos/inputs.c freertos/leds_task.c
        freertos/sound_task.c freertos/display_task.c freertos/storage_task.c freertos/commands.c
        freertos/melody.c freertos/ui.c)
    set_target_properties(${name} PROPERTIES SUFFIX ".elf" LINK_DEPENDS ${linker_script})
    target_compile_definitions(${name} PRIVATE APP_VERSION="${version}" ${ARGN})
    target_link_libraries(${name} PRIVATE board console leds joystick touch sd audio_codec audio_out sdram lcd lvgl freertos mcuboot_app)
    target_link_options(${name} PRIVATE
        -T${linker_script}
        -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/${name}.map)
    add_custom_command(TARGET ${name} POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${name}> ${CMAKE_CURRENT_BINARY_DIR}/${name}.bin
        COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${name}>
        VERBATIM)
    sign_for_mcuboot(${name} ${version})
endfunction()

add_freertos_app(app_freertos          6.29.0)
# Variantes de test : jamais confirmée (retour arrière), clignoteur bloqué (chien de garde)
add_freertos_app(app_freertos_noconfirm 6.29.1 APP_NO_CONFIRM)
add_freertos_app(app_freertos_hang      6.29.2 APP_SIMULATE_HANG)
