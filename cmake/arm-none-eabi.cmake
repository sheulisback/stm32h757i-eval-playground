# Chaîne de compilation GCC arm-none-eabi pour le Cortex-M7 de la STM32H757.
# Les outils sont cherchés dans le PATH, puis dans STM32CubeCLT (variable STM32CLT_PATH).

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

# Pas d'exécutable de test lors de la détection du compilateur (pas d'OS sur la cible)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(_hints "$ENV{STM32CLT_PATH}/GNU-tools-for-STM32/bin")
find_program(CMAKE_C_COMPILER   arm-none-eabi-gcc     HINTS ${_hints} REQUIRED)
find_program(CMAKE_ASM_COMPILER arm-none-eabi-gcc     HINTS ${_hints} REQUIRED)
find_program(CMAKE_OBJCOPY      arm-none-eabi-objcopy HINTS ${_hints} REQUIRED)
find_program(CMAKE_SIZE         arm-none-eabi-size    HINTS ${_hints} REQUIRED)

# Cortex-M7 avec FPU double précision (FPv5-D16)
set(MCU_FLAGS "-mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard")

set(CMAKE_C_FLAGS_INIT   "${MCU_FLAGS} -ffunction-sections -fdata-sections -Wall -Wextra -g3")
set(CMAKE_ASM_FLAGS_INIT "${MCU_FLAGS} -x assembler-with-cpp -g3")
set(CMAKE_EXE_LINKER_FLAGS_INIT
    "${MCU_FLAGS} --specs=nano.specs --specs=nosys.specs -Wl,--gc-sections -Wl,--print-memory-usage")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
