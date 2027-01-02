cmake_minimum_required(VERSION 3.20)
# Counter-Strike (Xbox) static recompilation -- clean restart (CS2).
# Toolkit: private clone at tools/xboxrecomp pinned in dependencies.json.
project(cs2_xbox_recomp C CXX)

if(MSVC)
    # The toolkit builds its libraries with /O2 even in Debug; /RTC1 conflicts.
    string(REPLACE "/RTC1" "" CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG}")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX)

# The player build (scripts/build_installer.py): the C runtime linked in, so a PC
# with no Visual C++ redistributable runs it; its data in %LOCALAPPDATA% and a
# log file per run (src/main.c player_setup, src/cs_diag.c); and symbols for
# every release, kept on the build PC and never shipped -- a player's freeze or
# crash report gives code offsets, scripts/symbolize_log.py names them.
# Set before the toolkit is added, so its libraries use the same runtime.
option(CS_RELEASE "Player build for the installer" OFF)
if(CS_RELEASE)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_definitions(CS_RELEASE=1)
    if(MSVC)
        string(APPEND CMAKE_EXE_LINKER_FLAGS_RELWITHDEBINFO " /OPT:REF /OPT:ICF")
    endif()
endif()

set(XBOXRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tools/xboxrecomp" CACHE PATH "xboxrecomp root")
if(NOT EXISTS "${XBOXRECOMP_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "xboxrecomp missing at ${XBOXRECOMP_DIR}; run scripts/setup.ps1")
endif()
# SDL3 for the controllers: the pinned release in dependencies.json, unpacked into .deps by
# scripts/setup.ps1. The toolkit needs only its headers; SDL3.dll goes beside
# the game, which loads it at run time.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/dependencies.json" CS_DEPS_JSON)
string(JSON CS_SDL3_VERSION GET "${CS_DEPS_JSON}" sdl3 version)
set(CS_SDL3_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.deps/SDL3-${CS_SDL3_VERSION}")
if(EXISTS "${CS_SDL3_DIR}/include/SDL3/SDL.h")
    set(RECOMP_SDL3_INCLUDE_DIR "${CS_SDL3_DIR}/include" CACHE PATH "" FORCE)
else()
    message(FATAL_ERROR "SDL3 ${CS_SDL3_VERSION} missing at ${CS_SDL3_DIR}; run scripts/setup.ps1")
endif()
add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)

# The Vulkan renderer (src/cs_vk.c on src/vk). Vulkan itself is loaded at run time (volk), so a PC without it starts with
# Direct3D 11; glslang turns the shaders written while playing into SPIR-V. All three pinned in dependencies.json.
foreach(D volk/volk.c Vulkan-Headers/include/vulkan/vulkan.h glslang/CMakeLists.txt)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/${D}")
        message(FATAL_ERROR ".deps/${D} is missing; run scripts/setup.ps1")
    endif()
endforeach()
set(ENABLE_HLSL ON CACHE BOOL "" FORCE)
set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(.deps/glslang ${CMAKE_BINARY_DIR}/glslang EXCLUDE_FROM_ALL)
add_library(cs_vulkan STATIC src/vk/vk_core.c src/vk/vk_bc.c src/vk/vk_cache.c src/vk/vk_output.c .deps/volk/volk.c)
target_include_directories(cs_vulkan PRIVATE src/vk/win PUBLIC .deps/volk .deps/Vulkan-Headers/include)
target_compile_definitions(cs_vulkan PRIVATE VK_USE_PLATFORM_WIN32_KHR _CRT_SECURE_NO_WARNINGS PUBLIC VK_NO_PROTOTYPES)
target_compile_options(cs_vulkan PRIVATE /std:c11 /experimental:c11atomics /FIvolk.h /W1 /we4013)
add_library(cs_vk_hlsl STATIC src/vk/vk_hlsl.cpp)
target_compile_definitions(cs_vk_hlsl PRIVATE ENABLE_HLSL=1 _CRT_SECURE_NO_WARNINGS)
target_include_directories(cs_vk_hlsl PRIVATE .deps/Vulkan-Headers/include)
target_compile_options(cs_vk_hlsl PRIVATE /EHsc /W1)
target_link_libraries(cs_vk_hlsl PRIVATE glslang SPIRV glslang-default-resource-limits)
target_link_libraries(cs_vulkan PRIVATE cs_vk_hlsl)

# Pure pipeline output; never edited by hand.
file(GLOB RECOMP_GEN_SOURCES CONFIGURE_DEPENDS "src/recomp/gen/*.c")
if(NOT RECOMP_GEN_SOURCES)
    message(FATAL_ERROR "src/recomp/gen is empty; run scripts/pipeline.py")
endif()

set(GAME_SOURCES
    src/main.c
    src/recomp_manual.c
    src/cs_gpu.c
    src/cs_d3d11.c
    src/cs_vk.c
    src/cs_vk_win.c
    src/cs_render.c
    src/cs_texture_pack.c
    src/cs_prof.c
    src/cs_vsh_hlsl.c
    src/cs_rc_hlsl.c
    src/cs_kernel.c
    src/cs_account.c
    src/cs_launch.c
    src/cs_settings.c
    src/cs_overlay.c
    src/cs_page.c
    src/cs_options.c
    src/cs_lang.c
    src/cs_borders.c
    src/cs_border_draw.c
    src/cs_pad.c
    src/cs_gyro.c
    src/cs_ui.c
    src/cs_keys.c
    src/cs_diag.c
    src/cs_frame.c
    src/cs_content.c
    src/cs_mouse.c
    src/cs_bot.c
    src/cs_wide.c
    src/cs_wide_art.c
    src/cs_prompt.c
    src/cs_prompt_art.c
    src/cs_voice.c
    installer/tu_apply.c
    resources/cs.rc
)

option(CS_GEN_INLINE "MSVC: /Ob2 /GS- for the generated code (measured: no gain)" OFF)
if(MSVC AND NOT CMAKE_C_COMPILER_ID STREQUAL "Clang" AND CS_GEN_INLINE)
    # RelWithDebInfo is /Ob1 (explicit inline only); translated functions are
    # wall-to-wall small helpers. /GS- drops the per-call stack cookie: the
    # generated code's own stack is the guest's, in guest memory.
    set_property(SOURCE ${RECOMP_GEN_SOURCES} APPEND PROPERTY COMPILE_OPTIONS /Ob2 /GS-)
endif()
# Register promotion in the generated code (pipeline --promote-regs emits the
# hooks; see RECOMP_REG_PROMOTE in recomp_types.h): translated functions keep
# the guest registers in locals between calls instead of thread-local memory.
# Generated sources only -- hand-written replacements use the register names
# against the globals.
option(CS_REG_PROMOTE "Keep guest registers in locals in the generated code" ON)
if(CS_REG_PROMOTE)
    set_property(SOURCE ${RECOMP_GEN_SOURCES} APPEND PROPERTY COMPILE_DEFINITIONS RECOMP_REG_PROMOTE)
endif()
# Diagnostic: every direct call in the generated code checks that the callee
# kept ebx/esi/edi/esp (RECOMP_ABI_CHECK in recomp_types.h); [ABI] lines name
# the first offenders. Costs a few compares per call.
option(CS_ABI_CHECK "Check callee-saved registers across generated calls" OFF)
if(CS_ABI_CHECK)
    set_property(SOURCE ${RECOMP_GEN_SOURCES} APPEND PROPERTY COMPILE_DEFINITIONS RECOMP_ABI_CHECK)
    set_property(SOURCE src/cs_kernel.c APPEND PROPERTY COMPILE_DEFINITIONS CS_ABI_CHECK)
endif()

add_executable(${PROJECT_NAME} WIN32 ${GAME_SOURCES} ${RECOMP_GEN_SOURCES})
target_link_libraries(${PROJECT_NAME} PRIVATE xboxrecomp cs_vulkan)
target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/installer
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/recomp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/recomp/gen
    ${XBOXRECOMP_DIR}/include
    ${XBOXRECOMP_DIR}/src/usb
    ${XBOXRECOMP_DIR}/src/kernel
    ${XBOXRECOMP_DIR}/src
)
target_link_libraries(${PROJECT_NAME} PRIVATE
    d3d11 dxgi dxguid d3dcompiler
    winmm dbghelp shell32
)
# The test player (src/cs_bot.c), for watching the game play itself: never in a build for players, so with it the program
# gets another name, which no installer looks for.
option(CS_TEST_BOT "Test build with the bot" OFF)
if(CS_TEST_BOT)
    set_property(SOURCE src/cs_bot.c src/cs_mouse.c src/recomp_manual.c src/cs_overlay.c src/cs_render.c src/cs_vk.c src/cs_d3d11.c src/cs_diag.c APPEND PROPERTY COMPILE_DEFINITIONS CS_TEST_BOT)
    set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME cs2_bot_test)
endif()
# The licences of what the Vulkan renderer builds in, beside the game (the installer ships them).
file(READ .deps/volk/LICENSE.md CS_LIC_VOLK)
file(READ .deps/glslang/LICENSE.txt CS_LIC_GLSLANG)
file(READ .deps/Vulkan-Headers/LICENSE.md CS_LIC_HEADERS)
file(WRITE ${CMAKE_BINARY_DIR}/Vulkan-LICENSES.txt "volk\n====\n\n${CS_LIC_VOLK}\n\nVulkan-Headers\n==============\n\n${CS_LIC_HEADERS}\n\nglslang\n=======\n\n${CS_LIC_GLSLANG}\n")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_BINARY_DIR}/Vulkan-LICENSES.txt "$<TARGET_FILE_DIR:${PROJECT_NAME}>/Vulkan-LICENSES.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/borders" "$<TARGET_FILE_DIR:${PROJECT_NAME}>/borders")
if(RECOMP_SDL3_INCLUDE_DIR)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CS_SDL3_DIR}/lib/x64/SDL3.dll" "$<TARGET_FILE_DIR:${PROJECT_NAME}>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CS_SDL3_DIR}/LICENSE.txt" "$<TARGET_FILE_DIR:${PROJECT_NAME}>/SDL3-LICENSE.txt")
endif()
if(MSVC)
    target_link_options(${PROJECT_NAME} PRIVATE /LARGEADDRESSAWARE)
    # The player build names its .pdb without the build folder (symbolize_log.py finds it by id).
    if(CS_RELEASE)
        target_link_options(${PROJECT_NAME} PRIVATE /PDBALTPATH:cs2_xbox_recomp.pdb)
    endif()
    # /FS: parallel cl.exe instances share one PDB.
    target_compile_options(${PROJECT_NAME} PRIVATE /bigobj /FS)
endif()
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    # clang-cl (configure with -T ClangCL). The generated code keeps guest
    # registers and the x87 stack in thread-local globals and reaches guest
    # memory through volatile pointers; MSVC assumes every such store may
    # alias them and reloads the TLS block and memory base after each one.
    # Type-based aliasing lets clang keep those in host registers. Guest
    # memory is only ever touched through the volatile MEM* accessors, which
    # are never reordered against each other, so the generated code does no
    # type punning that strict aliasing could break. Generated sources only:
    # the hand-written runtime is left with clang-cl's MSVC-like default.
    set_source_files_properties(${RECOMP_GEN_SOURCES} PROPERTIES
        COMPILE_OPTIONS "/clang:-fstrict-aliasing;/clang:-fms-compatibility-version=19.20;-Wno-everything")
endif()

# config.exe: the player's settings program (Video and Controls), next to the
# game. Shares settings.ini with the game (src/cs_settings.c) and writes the
# keymap.ini the toolkit's keyboard reads, with the toolkit's own key names.
add_executable(config WIN32
    config/config.c
    resources/config.rc
    src/cs_settings.c
    src/cs_keys.c
    src/cs_ui.c
    src/cs_page.c
    src/cs_options.c
    src/cs_lang.c
    src/cs_borders.c
    src/cs_border_draw.c
    ${XBOXRECOMP_DIR}/src/input/input_map.c
    ${XBOXRECOMP_DIR}/src/input/keyboard.c
)
target_include_directories(config PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${XBOXRECOMP_DIR}/src/input
    ${XBOXRECOMP_DIR}/src
)
target_link_libraries(config PRIVATE comctl32 shell32 version advapi32 user32)

# The installer's import tool (not installed; Setup runs it from its temp folder) and
# RecompLauncher's prepare step: copies the game files from the player's own disc.
# insignia_setup.exe: puts the player's own console identity (EEPROM, hard-drive
# key) and Xbox Live account into the game's data folder, for Insignia.
add_executable(insignia_setup WIN32
    insignia/insignia_setup.c
    resources/insignia.rc
    src/cs_settings.c
    src/cs_ui.c
    src/cs_options.c
    src/cs_lang.c
    src/cs_borders.c
)
target_include_directories(insignia_setup PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(insignia_setup PRIVATE comctl32 comdlg32 shell32 user32 advapi32 gdi32)

# The texture pack's download and unpacking (LZMA SDK, public domain) are the Linux port's.
set(CS_LZMA ${CMAKE_CURRENT_SOURCE_DIR}/third_party/lzma)
add_library(lzma7z STATIC ${CS_LZMA}/7zAlloc.c ${CS_LZMA}/7zArcIn.c ${CS_LZMA}/7zBuf.c ${CS_LZMA}/7zCrc.c ${CS_LZMA}/7zCrcOpt.c
    ${CS_LZMA}/7zDec.c ${CS_LZMA}/7zFile.c ${CS_LZMA}/7zStream.c ${CS_LZMA}/Bcj2.c ${CS_LZMA}/Bra.c ${CS_LZMA}/Bra86.c
    ${CS_LZMA}/BraIA64.c ${CS_LZMA}/CpuArch.c ${CS_LZMA}/Delta.c ${CS_LZMA}/Lzma2Dec.c ${CS_LZMA}/LzmaDec.c)
add_executable(cs_import installer/cs_import.c installer/tu_apply.c port/src/texpack.c)
target_include_directories(cs_import PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/installer ${CMAKE_CURRENT_SOURCE_DIR}/port/src ${CS_LZMA})
target_link_libraries(cs_import PRIVATE lzma7z)
target_link_libraries(cs_import PRIVATE bcrypt shell32 cabinet)
target_compile_definitions(cs_import PRIVATE UNICODE _UNICODE)

# cs_texture_download.exe: the hi-res texture add-on Setup's downloader (WinHTTP,
# resumable, size + pinned SHA-256 checked). Embedded in the add-on Setup only.
add_executable(cs_texture_download installer/texture_download.c)
target_link_libraries(cs_texture_download PRIVATE winhttp bcrypt shell32)
set_property(TARGET cs_texture_download PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
