add_library(aurora_gx STATIC
        lib/gfx/crt_off.cpp
        lib/gfx/pipeline_cache.cpp
        lib/gx/mblur.cpp
        lib/gx/sload.cpp
        lib/gx/sload_numbers.cpp
        lib/gx/gbuffer.cpp
        lib/gfx/encoding.cpp
        lib/gfx/frame.cpp
        lib/gfx/stagelog.cpp
        lib/gfx/efb_readback.cpp
        lib/gfx/recording.cpp
        lib/gfx/render_worker.cpp
        lib/gfx/resource_cache.cpp
        lib/gfx/dds_io.cpp
        lib/gfx/texture.cpp
        lib/gfx/texture_format.cpp
        lib/gfx/texture_convert.cpp
        lib/gfx/texture_replacement.cpp
        lib/fzr/fzr.cpp
        lib/fzr/batch.cpp
        lib/fzr/gen.cpp
        lib/fzr/stagecpu.cpp
        lib/fzr/uber.cpp
        lib/fzr/program.cpp
        lib/fzr/gma.cpp
        lib/fzr/text.cpp
        lib/fzr/forms.cpp
        lib/fzr/handlers.cpp
        lib/fzr/disc_walk.cpp
        lib/fzr/imm_seed.cpp
        lib/fzr/shadow.cpp
        lib/fzr/rec_decode.cpp
        lib/fzr/imm_forms.cpp
        lib/fzr/imm_state.cpp
        lib/fzr/stream.cpp
        lib/fzr/tlist.cpp
        lib/fzr/part_copies.cpp
        lib/fzr/part_models.cpp
        lib/fzr/kit.cpp
        lib/fzr/models_draw.cpp
        lib/fzr/world.cpp
        lib/fzr/models_entry.cpp
        lib/fzr/material.cpp
        lib/fzr/geom.cpp
        lib/fzr/order.cpp
        lib/fzr/gen_attr.cpp
        lib/fzr/gen_info.cpp
        lib/fzr/gen_source.cpp
        lib/fzr/gen_pipeline.cpp
        lib/gfx/host_view.cpp
        lib/fzr/tri_index.cpp
        lib/gx/redraw.cpp
        lib/gx/recomp.cpp
        lib/gx/pipe.cpp
        lib/gx/texture.cpp
        lib/dolphin/gx/GXFrameBuffer.cpp
        lib/dolphin/gx/GXTexture.cpp
        lib/gfx/png_io.cpp
        lib/gfx/png_io.hpp
)
# (nogxC2, R1 part B) THE GX PATH IS DELETED: its decode units (lib/gx/command_processor regs fifo dl gx shader_info shader pipeline
# attr_fmt) and the census (gx_reads) are gone from the tree; the pipe writer and the stream's lifecycle Aurora's own GX calls use
# live in lib/gx/pipe.cpp. Ray tracing (rt_capture, soft_cards) was left out at the import.
add_library(aurora::gx ALIAS aurora_gx)
set_target_properties(aurora_gx PROPERTIES FOLDER "aurora")

target_link_libraries(aurora_gx PUBLIC aurora::core xxHash::xxhash)
# (ray tracing parked: its live pass, rt_live.cpp and rt.hlsl, left out of the import; lib/gx/rt_parked.hpp)
target_link_libraries(aurora_gx PRIVATE absl::btree absl::flat_hash_map PNG::PNG)
# (render1-vk2) THE VULKAN BACKEND (lib/vk, AURORA_BACKEND=vk): the device and core resource API, the generator's GLSL output and
# glslang; the Vulkan headers; the loader opened at run time (no import library). (render1-vk35) glslang, Vulkan-Headers and VMA
# are pinned here by exact commit like the other dependencies (extern/CMakeLists.txt): fetched by FetchContent, or taken offline
# from FETCHCONTENT_SOURCE_DIR_GLSLANG / _VULKAN_HEADERS / _VMA (the build scripts give the house's local copies: Dolphin's
# Externals at these same commits). Their notices: THIRD-PARTY-NOTICES.md (aurora-present.dll).
include(FetchContent)
FetchContent_Declare(vulkan_headers  # 1.4.307
  GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git
  GIT_TAG 39f924b810e561fd86b2558b6711ca68d4363f68
  SOURCE_SUBDIR no-cmake  # (headers only: populated, not added)
)
FetchContent_Declare(vma  # Vulkan Memory Allocator 3.2.0, for the backend's memory; the textures' mirror (lib/vk/textures.cpp)
  GIT_REPOSITORY https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git
  GIT_TAG 3bab6924988e5f19bf36586a496156cf72f70d9f
  SOURCE_SUBDIR no-cmake  # (headers only: populated, not added)
)
FetchContent_MakeAvailable(vulkan_headers vma)
set(AURORA_VK_HEADERS "${vulkan_headers_SOURCE_DIR}/include")
set(AURORA_VK_VMA "${vma_SOURCE_DIR}/include")
target_include_directories(aurora_gx PRIVATE ${AURORA_VK_VMA})
target_sources(aurora_gx PRIVATE lib/vk/textures.cpp)
if (NOT TARGET glslang)
  set(ENABLE_PCH OFF CACHE BOOL "" FORCE)
  set(BUILD_EXTERNAL OFF CACHE BOOL "" FORCE)
  set(SKIP_GLSLANG_INSTALL ON CACHE BOOL "" FORCE)
  set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
  set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
  set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
  set(ENABLE_CTEST OFF CACHE BOOL "" FORCE)
  set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
  set(ENABLE_EXCEPTIONS OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(glslang  # 16.0.0
    GIT_REPOSITORY https://github.com/KhronosGroup/glslang.git
    GIT_TAG a57276bf558f5cf94d3a9854ebdf5a2236849a5a
    EXCLUDE_FROM_ALL
  )
  FetchContent_MakeAvailable(glslang)
endif ()
target_sources(aurora_gx PRIVATE lib/vk/device.cpp lib/vk/lost.cpp lib/vk/lifecheck.cpp lib/vk/addrmap.cpp lib/vk/vk.cpp lib/vk/pipelines.cpp lib/vk/spirv_pack.cpp lib/vk/sets.cpp lib/vk/table.cpp lib/vk/layout_limits.cpp lib/vk/gx_buffers.cpp lib/vk/upload.cpp lib/vk/gpu_passes.cpp lib/vk/hidden.cpp)
# (render1-vk3) the window and its present: the surface, the swap chain, HDR10, the output pass (lib/vk/present.hpp, output.hpp);
# (render1-vk8) the present's pace (lib/vk/pace.hpp). (render1-vk94: the HDR HUD limit, gx/hdr_hud_vk, deleted)
target_sources(aurora_gx PRIVATE lib/vk/present.cpp lib/vk/output.cpp lib/vk/frame_tail.cpp lib/vk/pace.cpp)
# (render1-vk4) the post / scene passes on Vulkan (lib/gx/*_vk.cpp: images in, an image out)
target_sources(aurora_gx PRIVATE lib/gx/post_vk.cpp lib/gx/mblur_vk.cpp lib/gx/sload_vk.cpp lib/gx/gbuffer_vk.cpp lib/gx/overlay_vk.cpp lib/gx/copy_vk.cpp lib/gx/copy_pass_vk.cpp lib/gx/mirror_vk.cpp)
# (render1-vk39) the preparing ring's own pass (lib/vk/ring.cpp, in place of Dear ImGui's): its words' glyphs by FreeType
target_sources(aurora_gx PRIVATE lib/vk/ring.cpp)
target_link_libraries(aurora_gx PRIVATE Freetype::Freetype)
target_include_directories(aurora_gx PUBLIC ${AURORA_VK_HEADERS})
target_compile_definitions(aurora_gx PUBLIC VK_NO_PROTOTYPES)
target_link_libraries(aurora_gx PRIVATE glslang glslang-default-resource-limits SPIRV)
# (render1-vk15) aurora_core's files call into the Vulkan backend's (core.cpp -> mblur_vk, vk::ring, vk::tail), so the
# two static libraries depend on each other: said here, CMake repeats them on the link line. GNU ld reads each archive once, in
# order, so on Linux the .so was left with those symbols undefined (dlopen: "undefined symbol ...vk_ui9new_frameEb"); lld-link
# on Windows resolves backwards by itself. LINK_ONLY: aurora_core's compiles take nothing of aurora_gx's (no VK_NO_PROTOTYPES)
target_link_libraries(aurora_core PRIVATE $<LINK_ONLY:aurora_gx>)
if (NOT WIN32)
  target_link_libraries(aurora_gx PRIVATE ${CMAKE_DL_LIBS})
endif ()


