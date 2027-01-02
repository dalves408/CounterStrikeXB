# Counter-Strike (Xbox) for Linux and Android. (Windows: ../CMakeLists.txt.)
#   cmake -S port -B build_linux -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake_minimum_required(VERSION 3.20)
project(counterstrikexb C CXX)
if(NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "Use clang: -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++")
endif()
get_filename_component(CS_ROOT ${CMAKE_CURRENT_SOURCE_DIR} DIRECTORY)
set(XBOXRECOMP_DIR ${CS_ROOT}/tools/xboxrecomp CACHE PATH "The xboxrecomp toolkit")
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(XBOXRECOMP_SDL3 ON CACHE BOOL "" FORCE)
set(XBOXRECOMP_BUILD_D3D8 OFF CACHE BOOL "" FORCE)
set(XBOXRECOMP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
# No fused multiply-adds: they round differently, and the consoles of a system link match must compute the same.
add_compile_options(-ffp-contract=off -fno-strict-aliasing -fno-omit-frame-pointer -fsigned-char)
# The game's memory is always mapped at this address, so the game's code has it as a constant: free in every process of
# 64-bit Android and Linux (Java's heap is below 4 GB, programs and libraries far above).
add_compile_definitions(_GNU_SOURCE RECOMP_GUEST_BASE=0x1000000000ull)
if(ANDROID)      # where the game's registers are kept
    add_compile_options(-include ${CMAKE_CURRENT_SOURCE_DIR}/include/recomp_regs.h)
    if(ANDROID_ABI STREQUAL "arm64-v8a")     # instructions in the order small in-order cores like: big ones sort them out themselves
        add_compile_options(-mtune=cortex-a55)
    endif()
endif()
option(CS_RELEASE "Player build" OFF)
if(CS_RELEASE)
    add_compile_definitions(CS_RELEASE=1)
endif()

# Profile-guided build (Android, arm64). The game is thousands of functions of which a frame runs through a few hundred:
# with a recorded match the compiler lays those out next to each other and their usual path in a line, which small cores
# with small instruction caches need most.
#   -DCS_PGO=record   a test build that writes cs.profraw in its data folder (or the file CS_PGO_FILE) every ten seconds
#   -DCS_PGO=use      (default) built with port/android/cs.profdata, where there is one; a function that changed since is
#                     compiled as without. Made by: llvm-profdata merge --sparse -o port/android/cs.profdata cs.profraw
set(CS_PGO use CACHE STRING "record, use or off")
file(GLOB CS_PROFDATA CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/android/cs.profdata)     # noticed when it is added
if(ANDROID AND CS_PGO STREQUAL "record")
    add_compile_options($<$<COMPILE_LANGUAGE:C>:-fprofile-generate>)
    add_link_options(-fprofile-generate)
    add_compile_definitions(CS_PGO_RECORD)
elseif(ANDROID AND ANDROID_ABI STREQUAL "arm64-v8a" AND CS_PGO STREQUAL "use" AND CS_PROFDATA)
    add_compile_options($<$<COMPILE_LANGUAGE:C>:-fprofile-use=${CS_PROFDATA}> $<$<COMPILE_LANGUAGE:C>:-Wno-profile-instr-out-of-date>
                        $<$<COMPILE_LANGUAGE:C>:-Wno-profile-instr-unprofiled> -ffunction-sections)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CS_PROFDATA})
endif()

add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)

set(SRC ${CS_ROOT}/src)
# Pure pipeline output; never edited by hand.
file(GLOB GEN CONFIGURE_DEPENDS ${SRC}/recomp/gen/*.c)
if(NOT GEN)
    message(FATAL_ERROR "src/recomp/gen is empty; run scripts/pipeline.py")
endif()
set(CS_INCLUDES include ${SRC} ${SRC}/recomp ${SRC}/recomp/gen ${CS_ROOT}/installer
    ${XBOXRECOMP_DIR}/include ${XBOXRECOMP_DIR}/src ${XBOXRECOMP_DIR}/src/usb ${XBOXRECOMP_DIR}/src/kernel ${XBOXRECOMP_DIR}/src/input)

add_library(game_code STATIC ${GEN})
target_compile_options(game_code PRIVATE -O2 -w -fms-extensions)
target_compile_definitions(game_code PRIVATE RECOMP_REG_PROMOTE)
if(ANDROID)
    target_compile_definitions(game_code PRIVATE RECOMP_REGS_READY)
    # No stack canaries (the game's stack is its own memory), variables of this library without the detour through its
    # address table.
    target_compile_options(game_code PRIVATE -fno-stack-protector -fdirect-access-external-data)
endif()
target_include_directories(game_code PRIVATE ${CS_INCLUDES})

set(CS_SOURCES
    ${SRC}/recomp_manual.c ${SRC}/cs_gpu.c ${SRC}/cs_kernel.c ${SRC}/cs_account.c ${SRC}/cs_launch.c
    ${SRC}/cs_settings.c ${SRC}/cs_overlay.c ${SRC}/cs_ui.c ${SRC}/cs_page.c ${SRC}/cs_options.c ${SRC}/cs_lang.c ${SRC}/cs_borders.c ${SRC}/cs_border_draw.c ${SRC}/cs_pad.c ${SRC}/cs_gyro.c ${SRC}/cs_keys.c ${SRC}/cs_content.c ${SRC}/cs_mouse.c ${SRC}/cs_bot.c
    ${SRC}/cs_wide.c ${SRC}/cs_wide_art.c ${SRC}/cs_prompt.c ${SRC}/cs_prompt_art.c ${SRC}/cs_voice.c ${SRC}/cs_vsh_hlsl.c ${SRC}/cs_rc_hlsl.c
    src/main_posix.c src/render_null.c src/diag_posix.c src/window.c
    src/share_none.c src/mouse.c src/touch.c src/firstrun_posix.c src/identity.c src/live.c
    ${SRC}/cs_vk.c ${SRC}/cs_texture_pack.c ${SRC}/vk/vk_core.c ${SRC}/vk/vk_bc.c ${SRC}/vk/vk_cache.c ${SRC}/vk/vk_output.c
    src/win_extra.c src/user.c src/gdi.c src/proc.c)
option(CS_TEST_BOT "Test build with the bot (src/cs_bot.c)" OFF)
if(CS_TEST_BOT)
    set_property(SOURCE ${SRC}/cs_bot.c ${SRC}/cs_mouse.c ${SRC}/recomp_manual.c ${SRC}/cs_overlay.c APPEND PROPERTY COMPILE_DEFINITIONS CS_TEST_BOT)
endif()
# HLSL to SPIR-V: the system's glslang. Apart from the rest, whose 16-bit wchar_t C++'s library does not have.
find_path(GLSLANG_INC glslang/Public/ShaderLang.h REQUIRED)
if(ANDROID)
    find_library(VULKAN_LIB vulkan REQUIRED)
else()      # loaded at run time (volk), so Setup and the settings open on a system without it (scripts/setup.ps1 gets both)
    set(VULKAN_LIB "")
    set(CS_VOLK ${CS_ROOT}/.deps/volk CACHE PATH "volk's source")
    set(CS_VULKAN_HEADERS ${CS_ROOT}/.deps/Vulkan-Headers/include CACHE PATH "Vulkan's headers")
endif()
add_library(vk_hlsl STATIC ${SRC}/vk/vk_hlsl.cpp)
target_compile_options(vk_hlsl PRIVATE -O2 -Wno-everything)
target_compile_definitions(vk_hlsl PRIVATE ENABLE_HLSL=1)
target_include_directories(vk_hlsl PRIVATE ${GLSLANG_INC} ${GLSLANG_INC}/glslang)
set(GLSLANG_LIBS)
foreach(L glslang HLSL SPIRV glslang-default-resource-limits MachineIndependent OGLCompiler GenericCodeGen OSDependent SPIRV-Tools-opt SPIRV-Tools)
    find_library(LIB_${L} ${L})
    if(LIB_${L})
        list(APPEND GLSLANG_LIBS ${LIB_${L}})
    endif()
endforeach()
if(ANDROID)      # an app is a library that Android's own program loads (port/android)
    add_library(counterstrikexb SHARED ${CS_SOURCES} src/android.c src/regs_android.c)
    set_target_properties(counterstrikexb PROPERTIES OUTPUT_NAME main)
    target_link_libraries(counterstrikexb PRIVATE log android aaudio)
    target_link_options(counterstrikexb PRIVATE -Wl,-z,max-page-size=16384 -Wl,-Bsymbolic -Wl,--no-undefined)
else()
    # Setup, the settings program and the texture pack's unpacking (LZMA SDK, public domain) are in the same program
    set(LZ ${CS_ROOT}/third_party/lzma)
    add_library(lzma7z STATIC ${LZ}/7zAlloc.c ${LZ}/7zArcIn.c ${LZ}/7zBuf.c ${LZ}/7zCrc.c ${LZ}/7zCrcOpt.c ${LZ}/7zDec.c ${LZ}/7zFile.c
        ${LZ}/7zStream.c ${LZ}/Bcj2.c ${LZ}/Bra.c ${LZ}/Bra86.c ${LZ}/BraIA64.c ${LZ}/CpuArch.c ${LZ}/Delta.c ${LZ}/Lzma2Dec.c ${LZ}/LzmaDec.c)
    target_compile_options(lzma7z PRIVATE -O2 -w)
    add_executable(counterstrikexb ${CS_SOURCES} src/setup.c src/steam.c src/texpack.c ${CS_ROOT}/config/config.c)
    target_include_directories(counterstrikexb PRIVATE ${LZ})
    add_library(volk STATIC ${CS_VOLK}/volk.c)
    target_include_directories(volk PUBLIC BEFORE ${CS_VOLK} ${CS_VULKAN_HEADERS})
    target_compile_definitions(volk PUBLIC VK_NO_PROTOTYPES)
    set_property(SOURCE ${SRC}/cs_vk.c ${SRC}/vk/vk_core.c ${SRC}/vk/vk_output.c APPEND PROPERTY COMPILE_OPTIONS -include volk.h)
    target_link_libraries(counterstrikexb PRIVATE volk)
    target_link_libraries(counterstrikexb PRIVATE lzma7z)
    target_link_libraries(counterstrikexb PRIVATE pthread)
    add_custom_command(TARGET counterstrikexb POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory ${CS_ROOT}/borders $<TARGET_FILE_DIR:counterstrikexb>/borders)
endif()
target_compile_options(counterstrikexb PRIVATE -O2 -fms-extensions -fshort-wchar -Wno-everything)
target_include_directories(counterstrikexb PRIVATE ${CS_INCLUDES})
target_link_libraries(counterstrikexb PRIVATE -Wl,--start-group game_code xboxrecomp -Wl,--end-group
    vk_hlsl ${GLSLANG_LIBS} ${VULKAN_LIB} z m dl)
