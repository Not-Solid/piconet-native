# (render1-vk43, step 2d) the renderer's core: its start, frame end and stop (lib/core), the hidden window and SDL's pump (lib/window),
# the targets and host state (lib/screen), logs, files and threads. Aurora's start-up design (aurora.cpp, its config and C calls,
# system_info, time) is gone.
add_library(aurora_core STATIC
        lib/core.cpp
        lib/core.hpp
        lib/io.cpp
        lib/io.hpp
        lib/logging.cpp
        lib/thread.cpp
        lib/thread.hpp
        lib/window.cpp
        lib/window.hpp
        lib/screen/screen.cpp
        lib/screen/hdr.cpp
        lib/screen/vrr.cpp
)
add_library(aurora::core ALIAS aurora_core)
set_target_properties(aurora_core PROPERTIES FOLDER "aurora")

target_compile_definitions(aurora_core PUBLIC AURORA TARGET_PC=1)
target_include_directories(aurora_core PUBLIC include)
target_link_libraries(aurora_core PUBLIC fmt::fmt ${AURORA_SDL3_TARGET} xxHash::xxhash)
target_link_libraries(aurora_core PRIVATE absl::btree absl::flat_hash_map)

if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(aurora_core PUBLIC
            /Zc:__cplusplus # Enable updated `__cplusplus` macro
    )
endif ()

if (CMAKE_SYSTEM_NAME STREQUAL Windows)
    # (HDR's and VRR's questions to the display: DXGI)
    target_link_libraries(aurora_core PRIVATE DXGI.lib)
endif ()

# (render1-a1c) X11 for the window's present on Linux: the library that owns it links X11, so every consumer gets it
if (UNIX AND NOT APPLE AND NOT ANDROID)
    find_package(X11 REQUIRED)
    target_include_directories(aurora_core PRIVATE ${X11_INCLUDE_DIR})
    target_link_libraries(aurora_core PRIVATE ${X11_X11_LIB})
endif ()
