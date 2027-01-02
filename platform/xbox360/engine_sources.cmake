# What the console build takes from the shared engine (snesrecomp/) and the game (src/), for a host without SDL: the
# CPU, the SNES hardware, the saves and the sound delivery. Not the desktop host, launcher, netplay, mod loader or
# debug server; host_stubs.c answers the few calls into those.
set(SMW_ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")
get_filename_component(SMW_ROOT "${SMW_ROOT}" ABSOLUTE)
set(SMW_ENGINE "${SMW_ROOT}/snesrecomp/runner/src")
set(SMW_CORES "${SMW_ROOT}/snesrecomp/external/shared-cores")

set(_runtime common_cpu_infra common_rtl widescreen recomp_hw state_dump host_paths execution_mode cpu_state
    program_module program_sources program_source_cover rom_identity sha1 sha256 crc32 rom_patch generic_frame_driver
    beam_frame_driver beam_frame_driver_state cpu_trace audio_trace ppu_dma_trace mod_hook mod_group mod_operand
    mod_audio guarded_patch host_mesh host_mesh_builder util snapshot_guard foreign_controller framedump
    content_variant variant_selector audio_report)
set(_snes apu cart cpu dma last_cycle dsp dsp_clock dsp1 dsp1_hle joypad audio_shadow dsp_shadow msu1 color_lut ppu
    hd_jobs ppu_legacy sa1 sdd1 ws_shadow ws_picture_extend ws_guard ws_region snes snes_other spc superfx interp816
    tier2_capture interp_bridge cx4 metatile_background)
set(SMW_ENGINE_SOURCES "")
foreach(_f IN LISTS _runtime)
  list(APPEND SMW_ENGINE_SOURCES "${SMW_ENGINE}/${_f}.c")
endforeach()
foreach(_f IN LISTS _snes)
  list(APPEND SMW_ENGINE_SOURCES "${SMW_ENGINE}/snes/${_f}.c")
endforeach()
list(APPEND SMW_ENGINE_SOURCES
    "${SMW_CORES}/recomp-audio-core/src/recomp_audio.c"
    "${SMW_CORES}/recomp-persistence-core/src/atomic_file.c"
    "${SMW_CORES}/recomp-mod-core/src/rmod_crc32.c"
    "${SMW_CORES}/recomp-mod-core/src/rmod_sha256.c")

# The game's own code. The Falcon and co-op bodies are here because the recompiled program's hooks call them; both
# mods stay off. Not main.c, smw_replay.c, coop_storage.c or the mod loader's plugins (desktop).
set(SMW_GAME_SOURCES "")
foreach(_f smw_00 smw_cpu_infra smw_rtl smw_video smw_renderer smw_renderer_hooks smw_spc_player
    mods/falcon/falcon_locomotion mods/falcon/captain_falcon_foreign mods/falcon/smw_falcon_combat_policy
    mods/falcon/smw_falcon_combat_apply mods/falcon/falcon_presentation mods/falcon/smw_falcon_audio
    mods/falcon/smw_falcon_presentation_runtime
    mods/coop/coop_session mods/coop/coop_state mods/coop/coop_guest mods/coop/coop_machine mods/coop/coop_runtime
    mods/coop/coop_simulation mods/coop/coop_terrain mods/coop/coop_presentation)
  list(APPEND SMW_GAME_SOURCES "${SMW_ROOT}/src/${_f}.c")
endforeach()
list(APPEND SMW_GAME_SOURCES "${SMW_ROOT}/overrides/falcon/falcon_smw_adapter.c")

set(SMW_INCLUDES "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_CURRENT_LIST_DIR}/compat" "${SMW_ROOT}/src" "${SMW_ROOT}/recomp"
    "${SMW_ENGINE}" "${SMW_ENGINE}/snes" "${SMW_ENGINE}/desktop")
foreach(_c mod persistence input diagnostics presentation audio)
  list(APPEND SMW_INCLUDES "${SMW_CORES}/recomp-${_c}-core/include")
endforeach()

# The engine's player settings (snesrecomp/cmake/SnesBuildProfile.cmake, its "hle" path), without the histories.
set(SMW_DEFINITIONS
    SNESRECOMP_ENABLE_MODS=1 SNESRECOMP_EXECUTION_DEFAULT_MODE=SNESRECOMP_EXECUTION_MODE_ON SNESRECOMP_TRACE=0
    SNESRECOMP_DEBUG_RINGS=0 SNESRECOMP_CONTROL_SERVER=0 SNESRECOMP_QA_STOP_ON_MISS=0 SNESRECOMP_REVERSE_DEBUG=0
    SNESRECOMP_STANDARD_REVIEW=0 SNESRECOMP_PPU_8BPP_HLE=1 SNESRECOMP_DSP1_HLE=1 SNESRECOMP_APU_NATIVE=1
    SNESRECOMP_DSP_NATIVE_MIX=1 SNESRECOMP_INTERP_FUSED_ROM_READ=1 SNESRECOMP_PPU_SPAN_RENDERER=1
    SNESRECOMP_LEGACY_MODE7_NATIVE=1 SNESRECOMP_SA1_TIMER_NATIVE=1 SNESRECOMP_SUPERFX_IDLE_NATIVE=1
    SNESRECOMP_CRC32_SLICES=8 SNESRECOMP_PPU_DMA_HISTORY=0 SNESRECOMP_FRAME_FINGERPRINTS=0 SYSTEM_VOLUME_MIXER_AVAILABLE=0 SMW_DISABLE_LM=1 SMW_RASTER_TRACK_WRITES=1)

# smw_add_game(<library> <generated dir>): the whole game as a static library. The generated directory holds funcs.h
# and, recompiled from a ROM, the program; without the program the interpreter runs the ROM (gen_none.c).
function(smw_add_game target generated)
  file(GLOB _program CONFIGURE_DEPENDS "${generated}/*.c")
  if(NOT _program)
    set(_program "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/gen_none.c")
    message(STATUS "${target}: no recompiled program; the ROM is interpreted")
  else()
    list(LENGTH _program _count)
    message(STATUS "${target}: the recompiled program, ${_count} files")
    # Much code, little of it hot; and no variable tracking, which takes the compiler minutes on the large files.
    set_source_files_properties(${_program} PROPERTIES COMPILE_OPTIONS "-Os")
  endif()
  # The program as objects, not in the library: it registers itself from constructors, and a linker leaves out library
  # members nothing refers to, which would quietly interpret everything.
  add_library(${target}_program OBJECT ${_program})
  add_library(${target} STATIC ${SMW_ENGINE_SOURCES} ${SMW_GAME_SOURCES}
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/host_stubs.c" "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/sdl_xbox360.c"
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/smw_host.c" "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/smw_picture.c"
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/smw_cpu.c")
  # The game's frame hands each line to smw_picture.c, which has the engine draw it or keeps what the GPU needs.
  set_source_files_properties("${SMW_ROOT}/src/smw_rtl.c" PROPERTIES COMPILE_DEFINITIONS
      "ppu_runLine=smw_picture_run_line")
  foreach(_t IN ITEMS ${target} ${target}_program)
    target_include_directories(${_t} PUBLIC "${generated}" ${SMW_INCLUDES})
    target_compile_definitions(${_t} PUBLIC ${SMW_DEFINITIONS})
    target_compile_features(${_t} PUBLIC c_std_11)
    # compat/SDL.h stands in for the engine's SDL header everywhere. The engine's own warnings are its own business.
    target_compile_options(${_t} PRIVATE -include "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/compat/SDL.h" -w
        -fno-strict-aliasing -ffunction-sections -fdata-sections)
  endforeach()
  target_sources(${target} INTERFACE $<TARGET_OBJECTS:${target}_program>)
endfunction()

# smw_picture_shaders(<folder>): the picture's shaders, each a whole file, with the part they share put in: xsdk's
# build and OpenGL both take a shader as one.
function(smw_picture_shaders folder)
  set(from "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/shaders")
  file(READ "${from}/ppu_common.glsl" PPU_COMMON)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${from}/ppu_common.glsl")
  foreach(_s ppu.vert ppu_tiles.frag ppu_mode7.frag ppu_pixels.frag)
    configure_file("${from}/${_s}" "${folder}/${_s}" @ONLY)
  endforeach()
endfunction()
