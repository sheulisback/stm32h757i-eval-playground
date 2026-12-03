# Bootloader MCUboot (v2.5.0) pour la STM32H757I-EVAL.

set(MCUBOOT_DIR    ${THIRD_PARTY_DIR}/mcuboot)
set(BOOTUTIL_DIR   ${MCUBOOT_DIR}/boot/bootutil)
set(TINYCRYPT_DIR  ${MCUBOOT_DIR}/ext/tinycrypt/lib)
set(ASN1_DIR       ${MCUBOOT_DIR}/ext/mbedtls-asn1)

# Bootloader : secteur 0 de la banque 1 (voir port/include/flash_layout.h)
set(IMAGE_FLASH_ORIGIN 0x08000000)
set(IMAGE_FLASH_SIZE   128K)
set(linker_script ${CMAKE_CURRENT_BINARY_DIR}/mcuboot_bl.ld)
configure_file(${BOARD_LINKER_TEMPLATE} ${linker_script} @ONLY)

add_executable(mcuboot_bl
    boot/main.c
    boot/usb_update.c
    port/src/flash_map_backend.c
    port/src/flash_read_guarded.S
    port/src/keys.c
    port/src/sign_keys.c

    # Cœur de MCUboot : chargeur, échange "swap using move", vérification d'image
    ${BOOTUTIL_DIR}/src/loader.c
    ${BOOTUTIL_DIR}/src/swap_misc.c
    ${BOOTUTIL_DIR}/src/swap_move.c
    ${BOOTUTIL_DIR}/src/caps.c
    ${BOOTUTIL_DIR}/src/bootutil_misc.c
    ${BOOTUTIL_DIR}/src/bootutil_area.c
    ${BOOTUTIL_DIR}/src/bootutil_loader.c
    ${BOOTUTIL_DIR}/src/bootutil_public.c
    ${BOOTUTIL_DIR}/src/image_validate.c
    ${BOOTUTIL_DIR}/src/image_ecdsa.c
    ${BOOTUTIL_DIR}/src/bootutil_find_key.c
    ${BOOTUTIL_DIR}/src/bootutil_img_hash.c
    ${BOOTUTIL_DIR}/src/bootutil_img_security_cnt.c
    ${BOOTUTIL_DIR}/src/tlv.c
    ${BOOTUTIL_DIR}/src/fault_injection_hardening.c

    # Cryptographie : SHA-256 et ECDSA P-256 (tinycrypt), lecture de la clé (ASN.1)
    ${TINYCRYPT_DIR}/source/ecc.c
    ${TINYCRYPT_DIR}/source/ecc_dsa.c
    ${TINYCRYPT_DIR}/source/sha256.c
    ${TINYCRYPT_DIR}/source/utils.c
    ${ASN1_DIR}/src/asn1parse.c
    ${ASN1_DIR}/src/platform_util.c
)

target_include_directories(mcuboot_bl PRIVATE
    port/include
    ${BOOTUTIL_DIR}/include
    ${TINYCRYPT_DIR}/include
    ${ASN1_DIR}/include
)

target_link_libraries(mcuboot_bl PRIVATE board console usb_disk)

set_target_properties(mcuboot_bl PROPERTIES SUFFIX ".elf" LINK_DEPENDS ${linker_script})
target_link_options(mcuboot_bl PRIVATE
    -T${linker_script}
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/mcuboot_bl.map)

# --- Côté application : confirmation de l'image (boot_set_confirmed) ----------
# Mêmes accès flash que le bootloader, plus la partie "publique" de MCUboot qui
# lit et écrit la zone de suivi des slots.
add_library(mcuboot_app STATIC
    port/src/flash_map_backend.c
    port/src/flash_read_guarded.S
    ${BOOTUTIL_DIR}/src/bootutil_public.c
)
target_include_directories(mcuboot_app PUBLIC
    port/include
    ${BOOTUTIL_DIR}/include
)
target_link_libraries(mcuboot_app PUBLIC stm32h7_hal)

add_custom_command(TARGET mcuboot_bl POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:mcuboot_bl> ${CMAKE_CURRENT_BINARY_DIR}/mcuboot_bl.bin
    COMMAND ${CMAKE_OBJCOPY} -O ihex   $<TARGET_FILE:mcuboot_bl> ${CMAKE_CURRENT_BINARY_DIR}/mcuboot_bl.hex
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:mcuboot_bl>
    VERBATIM)
