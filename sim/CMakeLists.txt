cmake_minimum_required(VERSION 3.14)
project(eni_sim C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(eni_sim STATIC
    src/sim_environment.c
    src/sim_eeg_generator.c
    src/sim_bci_generator.c
)

target_include_directories(eni_sim PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(eni_sim PRIVATE m)
