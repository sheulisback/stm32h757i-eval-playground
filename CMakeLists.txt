cmake_minimum_required(VERSION 3.22)

project(stm32h757i_eval_playground C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

set(THIRD_PARTY_DIR ${CMAKE_SOURCE_DIR}/third_party)

add_subdirectory(common)
add_subdirectory(apps)
add_subdirectory(mcuboot)
