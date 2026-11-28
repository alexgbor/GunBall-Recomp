# Gun Ball Recomp
#
# runtime/: the board model (C11), the game's own code. tools/reference/: the verification tools on MAME 0.289's
# cores (C++20; never in the game): gref (the original 68000 program on MAME's 68000 core against the board model)
# and oracle_m68k (MAME's 68000 disassembler, for tools/core's compare_m68k_with_mame.py).
cmake_minimum_required(VERSION 3.20)
project(gunball VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(WIN32)
	set(GUNBALL_BIN_DIR ${CMAKE_SOURCE_DIR}/build/bin)
else()
	string(TOLOWER "${CMAKE_SYSTEM_NAME}" GUNBALL_SYSTEM)
	set(GUNBALL_BIN_DIR ${CMAKE_SOURCE_DIR}/build/bin-${GUNBALL_SYSTEM})
	add_compile_definitions(_GNU_SOURCE)
endif()
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${GUNBALL_BIN_DIR})
foreach(CONFIG Debug Release RelWithDebInfo MinSizeRel)
	string(TOUPPER ${CONFIG} CONFIG_UPPER)
	set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${CONFIG_UPPER} ${GUNBALL_BIN_DIR})
endforeach()
if(MSVC)
	set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
	add_compile_options(/utf-8)
	add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)

# --- the board model ---------------------------------------------------------------------------------------------
add_library(gunball_runtime STATIC
	runtime/src/board.c
	runtime/src/deco146.c
	runtime/src/deco146_table.c
	runtime/src/decocrpt_table.c
	runtime/src/h6280_base.c
	runtime/src/inflate.c
	runtime/src/oki6295.c
	runtime/src/regions.c
	runtime/src/rom_set.c
	runtime/src/sound.c
	runtime/src/video.c
	runtime/src/ym2151.c
)
target_include_directories(gunball_runtime PUBLIC runtime/include)

# --- the decompiled 68000 program (src/, generated from the user's ROM by tools/decompile.py; git-ignored) -------
if(EXISTS ${CMAKE_SOURCE_DIR}/src/table.c)
	file(GLOB GUNBALL_PROGRAM_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*.c")
	list(REMOVE_ITEM GUNBALL_PROGRAM_SOURCES "${CMAKE_SOURCE_DIR}/src/sound_h6280.c")
	add_library(gunball_program STATIC
		${GUNBALL_PROGRAM_SOURCES}
		runtime/src/game_program.c
		runtime/src/state.c
		runtime/src/tasks.c
	)
	target_include_directories(gunball_program PUBLIC ${CMAKE_SOURCE_DIR}/src runtime/include)
	if(EXISTS ${CMAKE_SOURCE_DIR}/src/sound_h6280.c)
		add_library(gunball_sound_aot STATIC "${CMAKE_SOURCE_DIR}/src/sound_h6280.c")
		target_include_directories(gunball_sound_aot PRIVATE runtime/include)
		target_link_libraries(gunball_program PUBLIC gunball_runtime gunball_sound_aot gunball_runtime)
	else()
		target_link_libraries(gunball_program PUBLIC gunball_runtime)
	endif()
	if(MSVC)
		target_compile_options(gunball_program PRIVATE /W2 /wd4101 /wd4102 /wd4146 /wd4244 /wd4267 /wd4310)
	endif()

	add_executable(gb_headless ports/headless/main.c)
	target_link_libraries(gb_headless PRIVATE gunball_program)

	# --- the game in a window (ports/sdl2): SDL2 from the system, or on Windows SDL2-devel-2.x.x-VC unpacked in
	# build/downloads/sdl2 ----------------------------------------------------------------------------------------
	file(GLOB GUNBALL_SDL2_HINT "${CMAKE_SOURCE_DIR}/build/downloads/sdl2/SDL2-*/cmake")
	find_package(SDL2 CONFIG QUIET HINTS ${GUNBALL_SDL2_HINT})
	if(SDL2_FOUND)
		add_executable(gunball
			ports/sdl2/main.c
			ports/sdl2/audio_out.c
			ports/sdl2/crt.c
			ports/sdl2/encoder.c
			ports/sdl2/hud.c
			ports/sdl2/menu.c
			ports/sdl2/recorder.c
			ports/sdl2/replays.c
			ports/sdl2/resampler.c
			ports/sdl2/rom_drop.c
			ports/sdl2/settings.c
			ports/sdl2/speedrun.c
			ports/sdl2/updater.c
			ports/sdl2/view.c
		)
		target_link_libraries(gunball PRIVATE gunball_program SDL2::SDL2)
		if(TARGET SDL2::SDL2main)
			target_link_libraries(gunball PRIVATE SDL2::SDL2main)
		endif()
		target_compile_definitions(gunball PRIVATE GUNBALL_VERSION="${PROJECT_VERSION}")
		if(WIN32)
			target_link_libraries(gunball PRIVATE winhttp mfplat mfreadwrite mfuuid ole32)
			set_target_properties(gunball PROPERTIES WIN32_EXECUTABLE TRUE)
			add_custom_command(TARGET gunball POST_BUILD
				COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL2::SDL2> $<TARGET_FILE_DIR:gunball>)
		else()
			find_package(Threads REQUIRED)
			target_link_libraries(gunball PRIVATE m Threads::Threads)
		endif()
	else()
		message(STATUS "No SDL2: the windowed game (gunball) is not built")
	endif()
endif()

# --- the reference tools: MAME's 68000 core (tools/core's vendored copy, its handlers written from m68000.lst at
# build time as MAME's build does; the direct ones only), with this project's stub of MAME's framework -------------
option(GUNBALL_REFERENCE "Build the reference tools (MAME's cores)" ON)
if(GUNBALL_REFERENCE)
	set(CORE_REFERENCE ${CMAKE_SOURCE_DIR}/tools/core/konami/reference)
	set(M68000 ${CORE_REFERENCE}/mame/m68000)
	set(M68000_GENERATED ${CMAKE_BINARY_DIR}/generated/cpu/m68000)
	set(M68000_OUTPUTS "")
	foreach(PART header:m68000-head.h decode:m68000-decode.cpp sdf:m68000-sdf.cpp sdp:m68000-sdp.cpp)
		string(REPLACE ":" ";" PART "${PART}")
		list(GET PART 0 MODE)
		list(GET PART 1 FILE)
		add_custom_command(OUTPUT ${M68000_GENERATED}/${FILE}
			COMMAND ${CMAKE_COMMAND} -E make_directory ${M68000_GENERATED}
			COMMAND Python3::Interpreter ${M68000}/m68000gen.py ${MODE} ${M68000}/m68000.lst ${M68000_GENERATED}/${FILE}
			DEPENDS ${M68000}/m68000gen.py ${M68000}/m68000.lst
			VERBATIM)
		list(APPEND M68000_OUTPUTS ${M68000_GENERATED}/${FILE})
	endforeach()
	add_library(m68000_reference STATIC
		${M68000}/m68000.cpp
		${M68000}/m68kdasm.cpp
		${CORE_REFERENCE}/m68000_spaces.cpp
		${M68000_OUTPUTS}
	)
	target_include_directories(m68000_reference PUBLIC ${CMAKE_SOURCE_DIR}/tools/reference/stub ${M68000} ${M68000_GENERATED})
	target_compile_features(m68000_reference PUBLIC cxx_std_20)
	if(MSVC)
		target_compile_options(m68000_reference PRIVATE /bigobj /wd4244 /wd4267 /wd4100 /wd4146 /wd4127)
	endif()

	add_executable(oracle_m68k ${CORE_REFERENCE}/oracle_m68k.cpp)
	target_link_libraries(oracle_m68k PRIVATE m68000_reference)

	add_executable(gref
		tools/reference/gref.cpp
		runtime/src/h6280.c
	)
	target_link_libraries(gref PRIVATE m68000_reference gunball_runtime)

	add_executable(ymcheck
		tools/reference/ymcheck.cpp
		tools/reference/mame/ymfm/ymfm_opm.cpp
	)
	target_include_directories(ymcheck PRIVATE tools/reference/mame/ymfm)
	target_compile_features(ymcheck PRIVATE cxx_std_17)
	target_link_libraries(ymcheck PRIVATE gunball_runtime)
endif()
