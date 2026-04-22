cmake_minimum_required(VERSION 3.18)
include(FetchContent)

set(TARGET SupercellFlashDiffer)
project(${TARGET})

file(GLOB_RECURSE SOURCES
    "source/*"
)

file(GLOB_RECURSE HEADERS
    "include/*"
)

# Adding WkCore
FetchContent_Declare(
    WorkshopCore
    GIT_REPOSITORY https://github.com/sc-workshop/workshop-core
    GIT_TAG main
)
FetchContent_MakeAvailable(WorkshopCore)

# Adding SupercellFlash
FetchContent_Declare(
    SupercellFlash
    GIT_REPOSITORY https://github.com/sc-workshop/SupercellFlash.git
    GIT_TAG main
)
FetchContent_MakeAvailable(SupercellFlash)

include(WkArgsparse)

wk_include_argparse()
add_executable(${TARGET} ${HEADERS} ${SOURCES})
source_group(TREE ${CMAKE_SOURCE_DIR} FILES ${SOURCES} ${HEADERS})
wk_project_setup(${TARGET}) 

target_link_libraries(
    ${TARGET} PRIVATE
    supercell::flash
	wk::core
)

# CPP 23
target_compile_features(
    ${TARGET} PRIVATE
    cxx_std_23
)