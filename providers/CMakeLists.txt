option(ENI_PROVIDER_NEURALINK "Enable Neuralink BCI adapter" ON)
option(ENI_PROVIDER_SIMULATOR "Enable BCI simulator (testing)" ON)
option(ENI_PROVIDER_GENERIC   "Enable generic decoder" ON)
option(ENI_PROVIDER_EEG       "Enable simulated EEG non-invasive BCI provider (synthetic data; no hardware attached)" ON)
option(ENI_PROVIDER_STIMULATOR_SIM "Enable simulated stimulator" ON)

set(PROVIDER_SOURCES "")
set(PROVIDER_DEFINITIONS "")
set(PROVIDER_INCLUDES "")

if(ENI_PROVIDER_SIMULATOR)
    list(APPEND PROVIDER_SOURCES simulator/simulator.c)
    list(APPEND PROVIDER_INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/simulator)
endif()

# The generic provider is a TCP-socket client (<sys/socket.h>). Bare-metal
# targets (CMAKE_SYSTEM_NAME=Generic, e.g. ARM Cortex-M via
# cmake/toolchain-arm-cortex-m4.cmake) have no sockets, so it is excluded
# there; the provider simply isn't registered on those targets.
if(ENI_PROVIDER_GENERIC AND NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
    list(APPEND PROVIDER_SOURCES generic/generic.c)
    list(APPEND PROVIDER_INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/generic)
endif()

if(ENI_PROVIDER_NEURALINK)
    list(APPEND PROVIDER_SOURCES neuralink/neuralink.c)
    list(APPEND PROVIDER_INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/neuralink)
    list(APPEND PROVIDER_DEFINITIONS ENI_HAS_NEURALINK)
endif()

if(ENI_PROVIDER_EEG)
    list(APPEND PROVIDER_SOURCES eeg/eeg.c)
    list(APPEND PROVIDER_INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/eeg)
    list(APPEND PROVIDER_DEFINITIONS ENI_HAS_EEG)
endif()

if(ENI_PROVIDER_STIMULATOR_SIM)
    list(APPEND PROVIDER_SOURCES stimulator_sim/stimulator_sim.c)
    list(APPEND PROVIDER_INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stimulator_sim)
    list(APPEND PROVIDER_DEFINITIONS ENI_HAS_STIMULATOR_SIM)
endif()

add_library(eni_providers STATIC ${PROVIDER_SOURCES})
target_include_directories(eni_providers PUBLIC ${PROVIDER_INCLUDES})
target_compile_definitions(eni_providers PUBLIC ${PROVIDER_DEFINITIONS})
target_link_libraries(eni_providers PUBLIC eni_common)

if(UNIX AND NOT APPLE)
    target_link_libraries(eni_providers PRIVATE m)
endif()

# generic.c uses Winsock. Its #pragma comment(lib) works with MSVC only, not
# with MinGW.
if(WIN32 AND ENI_PROVIDER_GENERIC)
    target_link_libraries(eni_providers PRIVATE ws2_32)
endif()

message(STATUS "  Providers: simulator=${ENI_PROVIDER_SIMULATOR} generic=${ENI_PROVIDER_GENERIC} neuralink=${ENI_PROVIDER_NEURALINK} eeg=${ENI_PROVIDER_EEG} stim_sim=${ENI_PROVIDER_STIMULATOR_SIM}")
