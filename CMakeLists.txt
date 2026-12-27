cmake_minimum_required(VERSION 3.16)

# TOMI_PLATFORM: pc (Windows/Linux) or vita (VitaSDK). For now the engine core and the headless
# tests are built; the platform layer's window / GL / sound parts (copied from the earlier ports)
# join in Phase 2-3.
set(TOMI_PLATFORM "pc" CACHE STRING "Target platform: pc or vita")
if(TOMI_PLATFORM STREQUAL "vita" AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(NOT DEFINED ENV{VITASDK})
    set(ENV{VITASDK} "C:/vitasdk")
  endif()
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "VitaSDK toolchain")
endif()
project(tomi_vita C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

find_package(ZLIB REQUIRED)

# ---- Lua 5.1.4 with the game's changes (src/lua/README.md) ----------------------------------
file(GLOB TOMI_LUA_SOURCES src/lua/*.c)
add_library(tomi_lua STATIC ${TOMI_LUA_SOURCES})
target_include_directories(tomi_lua PUBLIC src/lua)
target_compile_options(tomi_lua PRIVATE -w)

# ---- Speex 1.2.1 decoder (src/speex/README.md): the iPad voice lines -------------------------
file(GLOB TOMI_SPEEX_SOURCES src/speex/libspeex/*.c)
add_library(tomi_speex STATIC ${TOMI_SPEEX_SOURCES})
target_include_directories(tomi_speex PUBLIC src/speex/include PRIVATE src/speex/libspeex)
target_compile_definitions(tomi_speex PRIVATE HAVE_CONFIG_H)
target_compile_options(tomi_speex PRIVATE -w)

# ---- engine core: portable C++, no OS calls (only src/platform/platform.h) -------------------
add_library(tomi_engine STATIC
  src/engine/ttarch.cpp
  src/engine/resource.cpp
  src/engine/meta/meta.cpp
  src/engine/meta/meta_dialog.cpp
  src/engine/meta/meta_anim.cpp
  src/engine/meta/meta_render.cpp
  src/engine/anim/compressed_keys.cpp
  src/engine/anim/pose.cpp
  src/engine/render/mesh.cpp
  src/engine/render/texture.cpp
  src/engine/render/dxt_mips.cpp
  src/engine/render/font.cpp
  src/engine/render/text_layout.cpp
  src/engine/scene/footsteps.cpp
  src/engine/script/script_manager.cpp
  src/engine/script/api_log.cpp
  src/engine/script/lenc.cpp
  src/engine/script/api_thread.cpp
  src/engine/script/api_misc.cpp
  src/engine/script/port_menu.cpp
  src/engine/script/api_text.cpp
  src/engine/script/api_extra.cpp
  src/engine/script/api_later.cpp
  src/engine/script/api_property.cpp
  src/engine/script/api_agent.cpp
  src/engine/script/api_chore.cpp
  src/engine/script/api_container.cpp
  src/engine/script/api_dialog.cpp
  src/engine/script/api_saveload.cpp
  src/engine/save/save_load.cpp
  src/engine/dialog/dialog.cpp
  src/engine/dialog/dialog_manager.cpp
  src/engine/dialog/logic.cpp
  src/engine/dialog/subtitle.cpp
  src/engine/dialog/lipsync.cpp
  src/engine/sound/voice.cpp
  src/engine/sound/sound_system.cpp
  src/engine/sound/reverb.cpp
  src/engine/script/api_sound.cpp
  src/engine/script/api_node.cpp
  src/engine/script/api_walk.cpp
  src/engine/script/api_propcb.cpp
  src/engine/script/api_input.cpp
  src/engine/input/input.cpp
  src/engine/scene/selection.cpp
  src/engine/script/script_object.cpp
  src/engine/script/script_value.cpp
  src/engine/props/property_set.cpp
  src/engine/scene/world.cpp
  src/engine/scene/world_mirror.cpp
  src/engine/scene/node.cpp
  src/engine/scene/walkboxes.cpp
  src/engine/scene/walking.cpp
  src/engine/scene/chore_play.cpp
  src/engine/scene/chore_ready.cpp
  src/engine/scene/held_pose.cpp
  src/engine/scene/triggers.cpp
  src/engine/scene/style.cpp
  src/engine/profile.cpp
  src/engine/anim/keyframed.cpp
  src/engine/anim/mixer.cpp
  src/engine/anim/read_ahead.cpp
  src/platform/blocks.cpp
  src/engine/anim/lookat.cpp)
target_include_directories(tomi_engine PUBLIC src/engine src/platform)
target_link_libraries(tomi_engine PUBLIC ZLIB::ZLIB tomi_lua tomi_speex vorbisfile vorbis ogg)

# ---- headless tests (PC) ---------------------------------------------------------------------
if(TOMI_PLATFORM STREQUAL "vita")
  include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)
  # files, clock, log, saves, sound output (plat_vita.c, plat_audio_vita.c); trophy_vita.c has the
  # system dialog flag plat_vita_gl.c reads
  add_library(tomi_platform_vita STATIC src/platform/vita/plat_vita.c src/platform/vita/plat_audio_vita.c
    src/platform/vita/trophy_vita.c)
  target_include_directories(tomi_platform_vita PUBLIC src/platform src/platform/vita)
  target_link_libraries(tomi_platform_vita PUBLIC SceAudio_stub SceNpTrophy_stub_weak SceSysmodule_stub
    SceIofilemgr_stub SceLibKernel_stub SceSysmem_stub SceRtc_stub)
  target_link_libraries(tomi_engine PUBLIC tomi_platform_vita)
endif()

# ---- the scene renderer on the shared GL path (src/platform/gfx_gl.c, gl_api.c) ----------------
add_library(tomi_render STATIC src/engine/render/renderer.cpp src/engine/render/gxm_direct.cpp src/engine/render/text.cpp src/engine/render/dof.cpp src/engine/render/glow.cpp src/engine/render/half_layer.cpp src/engine/render/load_many.cpp src/engine/render/later_loads.cpp src/engine/render/pose_check.cpp src/platform/gfx_gl.c src/platform/gl_api.c src/platform/jobs.c)
target_link_libraries(tomi_render PUBLIC tomi_engine)

if(TOMI_PLATFORM STREQUAL "pc")
  add_library(tomi_platform_pc STATIC src/platform/pc/plat_pc.c)
  target_include_directories(tomi_platform_pc PUBLIC src/platform)
  target_link_libraries(tomi_engine PUBLIC tomi_platform_pc)
  add_executable(ttarch_check tests/ttarch_check.cpp)
  target_link_libraries(ttarch_check tomi_engine)
  add_executable(lua_check tests/lua_check.cpp)
  target_link_libraries(lua_check tomi_engine)
  # the engine's sound to the speakers (SDL2 audio only): script_run -p
  find_package(SDL2 REQUIRED)
  add_library(tomi_audio_sdl STATIC src/platform/pc/plat_audio_sdl.c)
  target_include_directories(tomi_audio_sdl PUBLIC src/platform)
  target_link_libraries(tomi_audio_sdl PUBLIC SDL2::SDL2)
  add_executable(script_run tests/script_run.cpp)
  target_link_libraries(script_run tomi_engine tomi_audio_sdl)
  add_executable(walk_check tests/walk_check.cpp)
  target_link_libraries(walk_check tomi_engine)
  add_executable(meta_check tests/meta_check.cpp)
  target_link_libraries(meta_check tomi_engine)
  add_executable(dialog_dump tests/dialog_dump.cpp)
  target_link_libraries(dialog_dump tomi_engine)
  add_executable(meta_tree tests/meta_tree.cpp)
  target_link_libraries(meta_tree tomi_engine)
  add_executable(tex_compare tests/tex_compare.cpp)
  target_link_libraries(tex_compare tomi_engine)
  add_executable(dxt_mips_check tests/dxt_mips_check.cpp)
  target_link_libraries(dxt_mips_check tomi_engine)
  add_executable(dxt_store_check tests/dxt_store_check.c)   # (the Vita's order of a DXT picture's blocks)
  target_include_directories(dxt_store_check PRIVATE src/platform)
  add_executable(mesh_compare tests/mesh_compare.cpp)
  target_link_libraries(mesh_compare tomi_engine)
  add_executable(vox_check tests/vox_check.cpp)
  target_link_libraries(vox_check tomi_engine)
  add_executable(pose_check tests/pose_check.cpp)
  target_link_libraries(pose_check tomi_engine)
  # a window (SDL2 + OpenGL): the renderer's test program
  find_package(OpenGL REQUIRED)
  add_library(tomi_window_pc STATIC src/platform/pc/plat_sdl.c)
  target_include_directories(tomi_window_pc PUBLIC src/platform)
  target_link_libraries(tomi_window_pc PUBLIC SDL2::SDL2 OpenGL::GL)
  target_link_libraries(tomi_render PUBLIC tomi_window_pc)
  add_executable(render_shot tests/render_shot.cpp)
  target_link_libraries(render_shot tomi_render)
  add_executable(blocks_check tests/blocks_check.cpp src/platform/blocks.cpp)
  target_include_directories(blocks_check PRIVATE src/platform)
  add_executable(save_later_check tests/save_later_check.cpp)
  target_link_libraries(save_later_check tomi_platform_pc)
  add_executable(load_many_check tests/load_many_check.cpp)
  target_link_libraries(load_many_check tomi_render)
  add_executable(later_loads_check tests/later_loads_check.cpp)
  target_link_libraries(later_loads_check tomi_render)
  add_executable(play tests/play.cpp)
  target_link_libraries(play tomi_render tomi_audio_sdl)
  # the game program (src/app/game_main.cpp): tomi <data folder>
  add_executable(tomi src/app/game_main.cpp src/app/episodes.cpp src/app/fps_overlay.cpp src/app/loading_screen.cpp)
  target_link_libraries(tomi tomi_render tomi_audio_sdl)
endif()

# ---- the Vita game program: build/vita/TOMI.vpk (title id TOMI00001), data in ux0:data/tomi ----
if(TOMI_PLATFORM STREQUAL "vita")
  # vitaGL (+ what it needs) under the shared GL path; the window / touch / buttons (plat_vita_gl.c)
  add_library(tomi_window_vita STATIC src/platform/vita/plat_vita_gl.c)
  target_include_directories(tomi_window_vita PUBLIC src/platform src/platform/vita)
  target_link_options(tomi_window_vita PUBLIC "-Wl,--wrap=shark_compile_shader_extended")   # (plat_vita_gl.c)
  # vitaGL: our own build when there is one - the SDK's version (2bdbe89) with HAVE_SHADER_CACHE=1, so
  # compiled shaders are kept in ux0:data/shader_cache/TOMI00001 and the start skips ~25 s of compiling
  # (tmp/vitagl: make HAVE_SHADER_CACHE=1, RECON 2026-12-17); else the SDK's. TOMI_VITAGL_LIB: another file.
  set(TOMI_VITAGL_LIB "${CMAKE_SOURCE_DIR}/tmp/vitagl/libvitaGL.a" CACHE FILEPATH "vitaGL to link (if it exists)")
  if(NOT EXISTS "${TOMI_VITAGL_LIB}")
    set(TOMI_VITAGL_LIB_USED vitaGL)
  else()
    set(TOMI_VITAGL_LIB_USED "${TOMI_VITAGL_LIB}")
    target_compile_definitions(tomi_render PRIVATE TOMI_VITAGL_HOOKS=1)   # (tools/vita/vitagl_tomi.patch)
    target_compile_definitions(tomi_window_vita PRIVATE TOMI_VITAGL_HOOKS=1)
  endif()
  message(STATUS "vitaGL: ${TOMI_VITAGL_LIB_USED}")
  target_link_libraries(tomi_window_vita PUBLIC tomi_platform_vita
    ${TOMI_VITAGL_LIB_USED} vitashark SceShaccCgExt mathneon taihen_stub SceShaccCg_stub SceKernelDmacMgr_stub
    SceGxm_stub SceDisplay_stub SceCtrl_stub ScePower_stub SceSysmem_stub SceIofilemgr_stub
    SceProcessmgr_stub SceLibKernel_stub SceAppMgr_stub SceAppUtil_stub SceCommonDialog_stub
    SceSysmodule_stub SceTouch_stub SceHid_stub SceMotion_stub stdc++ pthread m)
  target_link_libraries(tomi_render PUBLIC tomi_window_vita)
  add_executable(tomi_game src/app/game_main.cpp src/app/episodes.cpp src/app/fps_overlay.cpp src/app/loading_screen.cpp)
  target_link_libraries(tomi_game PRIVATE tomi_render)
  # the whole pthread library: libstdc++ only references pthread_mutex_lock & co. weakly, and without them
  # linked in every std::mutex lock is silently skipped (the mixer then raced the game thread and crashed)
  target_link_options(tomi_game PRIVATE -Wl,--whole-archive -lpthread -Wl,--no-whole-archive)
  # at least 8 KB between code and data, or vita-elf-create can crash (tools/vita/text_gap.ld, from an earlier port)
  target_link_options(tomi_game PRIVATE "-Wl,-T,${CMAKE_SOURCE_DIR}/tools/vita/text_gap.ld")
  # the C heap's size is chosen as the program starts, by the memory there is (plat_vita.c)
  target_link_options(tomi_game PRIVATE "-Wl,--wrap=_init_vita_heap")
  vita_create_self(tomi.self tomi_game UNSAFE)   # UNSAFE: scePowerSetArmClockFrequency
  # the bubble's picture / LiveArea: made from the user's data (never in git) into build/vita/sce_sys
  # when it exists; without them the Vita shows its default
  set(TOMI_SCE ${CMAKE_BINARY_DIR}/sce_sys)
  set(TOMI_SCE_FILES)
  foreach(f icon0.png livearea/contents/bg.png livearea/contents/startup.png livearea/contents/template.xml)
    if(EXISTS ${TOMI_SCE}/${f})
      list(APPEND TOMI_SCE_FILES FILE ${TOMI_SCE}/${f} sce_sys/${f})
    endif()
  endforeach()
  # ATTRIBUTE2 = 12 in param.sfo: the system gives the game 365 MB of main memory instead of 256 (the PC
  # toolchain's vita-mksfoex writes 0 when not told; newer ones write 12). It is read from the installed
  # app, so it takes one install of the .vpk itself (VitaShell) - copying only eboot.bin does not change it.
  if(NOT VITA_MKSFOEX_FLAGS MATCHES "ATTRIBUTE2")
    set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d ATTRIBUTE2=12")
  endif()
  vita_create_vpk(TOMI.vpk TOMI00001 tomi.self VERSION 01.20 NAME "Tales of Monkey Island" ${TOMI_SCE_FILES})
endif()
