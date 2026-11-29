# Added to a QMCPACK build through -DQMC_EMBED_SOURCE_DIR=<this directory>.
# The QMCPACK tree needs QMCMain::executeFurtherQMCSection, and the build
# needs -DCMAKE_POSITION_INDEPENDENT_CODE=ON: its static libraries go into
# this shared one.
add_library(qmcpackc_embed SHARED qmcpackc_embed.cpp)
target_include_directories(qmcpackc_embed PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(qmcpackc_embed PRIVATE qmc qmcdriver)
set_target_properties(qmcpackc_embed PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${qmcpack_BINARY_DIR}/lib)

add_executable(qmcpackc_embed_smoke embed_smoke.c)
target_link_libraries(qmcpackc_embed_smoke PRIVATE qmcpackc_embed)
set_target_properties(qmcpackc_embed_smoke PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${qmcpack_BINARY_DIR}/bin)
