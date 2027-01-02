cmake_minimum_required(VERSION 3.10..3.31)

project(ff7 C ASM)

set(CMAKE_C_STANDARD 11)

set(FF7_PSYZ
    src/pc/main.c
    src/pc/drive.c
    src/pc/stubs.c
    src/pc/stubs_field.c
    src/pc/char_id_to_entity.c
    src/pc/stubs_battle.c
    src/pc/stubs_akao.c
    src/pc/stubs_eqipmenu.c
    src/pc/stubs_itemmenu.c
    src/pc/stubs_shopmenu.c
    src/pc/stubs_formmenu.c
    src/pc/stubs_mgicmenu.c
    src/pc/stubs_patymenu.c
    src/pc/stubs_statmenu.c
    src/pc/stubs_chngmenu.c
    src/pc/stubs_world.c
    src/pc/lzs.c
    src/pc/gte_native.c
    src/pc/ps1prim.c
    src/pc/movie_native.c
    src/pc/otcheck.c
    src/pc/bgshot.c
    src/pc/overlay_reset.c
    src/pc/overlay_reset_names.c
)
if(N64)
    list(APPEND FF7_PSYZ src/main/unzip.c tools/psyz/psyz/src/n64/n64_boot.S)
else()
    list(APPEND FF7_PSYZ src/pc/unzip.c src/pc/softraster.c)
endif()

# The native MAGIC overlays: one generated wrapper for each overlay that
# src/pc/magic/LIST names (tools/native/native-magic.py)
if(N64)
    # On N64 (8 MiB RDRAM), link all 91 Midgar + core Disc 1 magic, limit break, battle item, and enemy attack overlays
    set(FF7_MAGIC_NATIVE_NAMES
        almighty angermax atomic awa ayasii barrier beat berserk bio biora
        blaver boost brand brizad brizara carel catastro cbreath cho_kyu climb
        conf daichi death debaria dejon dethper dokufuki echoes elevator escape
        esna faira fire flame gesui gravide gravira h_blow hado hakai
        hakou hakugek1 heist ho_den hvshot ito iyashi jaki jibaku1 kaen
        kama koudan1 kyogiri laser m_break mabaria mgbeam minimam missile mizu
        osen q_ketsu queik queir raise refrec renbaku resist rocket rollfire
        s_beam s_guard sailess scope shaku slipl slow smkball stop sumi
        suna tail tan tears threat thunder thundera todo veget wall wlaser
    )
else()
    file(STRINGS src/pc/magic/LIST FF7_MAGIC_NATIVE_NAMES)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/pc/magic/LIST)
endif()
foreach(name ${FF7_MAGIC_NATIVE_NAMES})
    list(APPEND FF7_PSYZ src/pc/magic/${name}.c)
endforeach()
if(N64)
    list(APPEND FF7_PSYZ src/pc/magic.c src/pc/magic_files_n64.c src/pc/stubs_magic.c src/pc/mini_ovl.c)
else()
    list(APPEND FF7_PSYZ src/pc/magic.c src/pc/magic_files.c src/pc/stubs_magic.c)
endif()

# The native minigame overlays: one generated wrapper for each C file of each
# overlay that src/pc/mini/LIST names (tools/native/native-mini.py). A wrapper
# includes the tools/str output of its file, so FF7_MINI is converted, not built.
if(N64)
    file(STRINGS src/pc/mini/LIST FF7_MINI_NATIVE_NAMES)
    # Fort Condor does not fit the overlay region (90 KB too large): a stub
    list(REMOVE_ITEM FF7_MINI_NATIVE_NAMES condor)
else()
    file(STRINGS src/pc/mini/LIST FF7_MINI_NATIVE_NAMES)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/pc/mini/LIST)
endif()
set(FF7_MINI)
foreach(name ${FF7_MINI_NATIVE_NAMES})
    file(GLOB wrappers CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} src/pc/mini/${name}/*.c)
    file(GLOB sources CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} src/mini/${name}/*.c)
    list(APPEND FF7_PSYZ ${wrappers})
    list(APPEND FF7_MINI ${sources})
    # the native C of the functions the overlay keeps in hand-written assembly
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/pc/mini_${name}.c)
        list(APPEND FF7_PSYZ src/pc/mini_${name}.c)
    endif()
endforeach()
list(APPEND FF7_PSYZ src/pc/stubs_mini.c src/pc/mini_native.c)

set(FF7_MAIN
    src/main/110B8.c
    src/main/144D8.c
    src/main/14C70.c
    src/main/15B44.c
    src/main/17238.c
    src/main/1C0EC.c
    src/main/1CDA4.c
    src/main/1F6B4.c
    src/main/26B70.c
    src/main/34F3C.c
    src/main/48F60.c
    src/main/akao_init.c
    src/main/akao.c
    src/main/btlinit.c
    src/main/btlrand.c
    src/main/cd.c
    src/main/input.c
    src/main/menutable.c
    src/main/ovl.c
    src/main/swirl.c
)

set(FF7_MENU
    src/menu/bginmenu.c
    src/menu/chngmenu.c
    src/menu/cnfgmenu.c
    src/menu/eqipmenu.c
    src/menu/formmenu.c
    src/menu/itemmenu.c
    src/menu/limtmenu.c
    src/menu/mgicmenu.c
    src/menu/namemenu.c
    src/menu/namemenu2.c
    src/menu/patymenu.c
    src/menu/savemenu.c
    src/menu/shopmenu.c
    src/menu/statmenu.c
    src/menu/title.c
)

set(FF7_MISC
    src/brom/brom.c
    src/dschange/dschange.c
    src/ending/ending.c
)

set(FF7_BATTLE
    src/battle/batini.c
    src/battle/batres.c
    src/battle/battle1.c
    src/battle/battle2.c
    src/battle/battle3.c
    src/battle/battle4.c
    src/battle/battle.c
    src/battle/battle_2BF4.c
    src/battle/battle_main.c
)

set(FF7_FIELD
    src/field/field_arrow.c
    src/field/field_battle.c
    src/field/field_bg.c
    src/field/field_camera.c
    src/field/field_debug.c
    src/field/field_dialog.c
    src/field/field_entity.c
    src/field/field_event.c
    src/field/field_fileInfo.c
    src/field/field_kawai_char_model.c
    src/field/field_loop.c
    src/field/field_main.c
    src/field/field_model.c
    src/field/field_opcodes.c
    src/field/field_rain.c
    src/field/field_rand.c
)

set(FF7_WORLD
    src/world/world2.c
    src/world/world.c
)

set(FF7_MAGIC
    src/magic/barrier.c
    src/magic/brizad.c
    src/magic/lv5deth.c
    src/magic/mabaria.c
    src/magic/sennkoku.c
    src/magic/thunder.c
)

set(FF7_STR_HOST "" CACHE FILEPATH "Path to host-compiled str executable")
if(FF7_STR_HOST)
    set(FF7_STR_BIN "${FF7_STR_HOST}")
    set(FF7_STR_DEP)
else()
    add_executable(str tools/str.c)
    set(FF7_STR_BIN $<TARGET_FILE:str>)
    set(FF7_STR_DEP str)
endif()

# Runs every source through tools/str and stores the resulting paths in out_var
function(ff7_str out_var)
    set(out)
    foreach(src ${ARGN})
        if(src MATCHES "\\.c$")
            list(APPEND out "${CMAKE_CURRENT_BINARY_DIR}/strd/${src}")
        else()
            list(APPEND out "${CMAKE_CURRENT_SOURCE_DIR}/${src}")
        endif()
    endforeach()
    set(${out_var} ${out} PARENT_SCOPE)
endfunction()

set(FF7_ALL ${FF7_PSYZ} ${FF7_MAIN} ${FF7_MENU} ${FF7_MISC} ${FF7_BATTLE}
    ${FF7_FIELD} ${FF7_WORLD} ${FF7_MINI} ${FF7_MAGIC})
if(N64)
    foreach(name ${FF7_MAGIC_NATIVE_NAMES})
        list(APPEND FF7_ALL src/magic/${name}.c)
    endforeach()
endif()
list(REMOVE_DUPLICATES FF7_ALL)
list(FILTER FF7_ALL INCLUDE REGEX "\\.c$")
foreach(src ${FF7_ALL})
    set(strd_src "${CMAKE_CURRENT_BINARY_DIR}/strd/${src}")
    get_filename_component(strd_dir ${strd_src} DIRECTORY)
    get_filename_component(src_dir ${src} DIRECTORY)
    if(N64)
        add_custom_command(
            OUTPUT ${strd_src}
            COMMAND ${CMAKE_COMMAND} -E make_directory "${strd_dir}"
            COMMAND ${FF7_STR_BIN} < ${CMAKE_CURRENT_SOURCE_DIR}/${src} > ${strd_src}.tmp
            COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/../fix_scratchpad < ${strd_src}.tmp > ${strd_src}
            DEPENDS ${src} ${FF7_STR_DEP}
        )
    else()
        add_custom_command(
            OUTPUT ${strd_src}
            COMMAND ${CMAKE_COMMAND} -E make_directory "${strd_dir}"
            COMMAND ${FF7_STR_BIN} < ${CMAKE_CURRENT_SOURCE_DIR}/${src} > ${strd_src}
            DEPENDS ${src} ${FF7_STR_DEP}
        )
    endif()
    set_source_files_properties(${strd_src} PROPERTIES
        INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/${src_dir}")
    list(APPEND FF7_STR_ALL ${strd_src})
endforeach()
# A MAGIC wrapper includes its overlay's C, which includes "magic.h"; the
# overlay's own directory is not the wrapper's
foreach(name ${FF7_MAGIC_NATIVE_NAMES})
    set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/strd/src/pc/magic/${name}.c" APPEND PROPERTY
        INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/src/magic")
endforeach()
# A minigame wrapper includes its file's tools/str output, which includes the
# overlay's headers. The minigames define functions `inline` that other files
# call (HighwayRiderAngle): GCC 2's rule, which -fgnu89-inline keeps.
foreach(name ${FF7_MINI_NATIVE_NAMES})
    file(GLOB wrappers CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} src/pc/mini/${name}/*.c)
    foreach(src ${wrappers})
        set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/strd/${src}" APPEND PROPERTY
            INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/src/mini/${name}")
        set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/strd/${src}" APPEND PROPERTY
            COMPILE_OPTIONS -fgnu89-inline)
    endforeach()
endforeach()
# Both targets share the generated sources, so they are produced once here
add_custom_target(${PROJECT_NAME}_strd DEPENDS ${FF7_STR_ALL})

foreach(group PSYZ MAIN MENU MISC BATTLE FIELD WORLD MAGIC)
    ff7_str(FF7_STR_${group} ${FF7_${group}})
endforeach()

if(N64)
    add_compile_options(-fno-strict-aliasing)
endif()
if(N64)
    option(FF7_RSP_MODELS "Transform and draw opaque battle models on the RSP" ON)
    option(FF7_RSP_MODELS_CHECK "Compare the RSP model results with the CPU and log" OFF)
    if(FF7_RSP_MODELS)
        add_compile_definitions(FF7_RSP_MODELS)
        if(FF7_RSP_MODELS_CHECK)
            add_compile_definitions(FF7_RSP_MODELS_CHECK)
        endif()
    endif()
endif()
add_subdirectory(tools/psyz/psyz)
target_include_directories(psyz PUBLIC tools/psyz/psyz/include)
target_compile_definitions(psyz PRIVATE __psyz)
psyz_title(psyz "Final Fantasy VII")
if(NOT N64)
    find_package(ZLIB REQUIRED)
endif()

function(ff7_configure target)
    add_dependencies(${target} ${PROJECT_NAME}_strd)
    psyz_strip_file_prefix(${target})
    if(N64)
        target_link_libraries(${target} PRIVATE
            -Wl,--start-group psyz dragon dragonsys c m gcc -Wl,--end-group)
        target_link_options(${target} PRIVATE
            "-L${N64_INST}/mips64-elf/lib"
            "-T${CMAKE_CURRENT_SOURCE_DIR}/../ff7_n64.ld"
            -Wl,--gc-sections
            # the minigame overlays share their addresses (ff7_n64.ld)
            -Wl,--no-check-sections
            -Wl,--wrap=__do_global_ctors
            -Wl,--wrap=malloc_uncached
            -Wl,--wrap=free_uncached
            -Wl,--wrap=malloc
            -Wl,--wrap=free
            -Wl,--wrap=memalign)
        target_compile_definitions(${target} PRIVATE N64=1 LIBDRAGON_PREVIEW=2)
    else()
        target_link_libraries(${target} PRIVATE psyz m ZLIB::ZLIB)
    endif()
    # src/pc/main.c logs each battle's random seed and its random draws (FF7_TRACE)
    # around the game's calls. A call inside btlrand.c itself is not wrapped.
    target_link_options(${target} PRIVATE -Wl,--wrap=SysInitRndTablePos -Wl,--wrap=SysGetRandomByteFromTable
        -Wl,--wrap=SysGetRandomByteRange -Wl,--wrap=SysRandomTwoBytes -Wl,--wrap=SysIncSeedForRandom
        -Wl,--wrap=rand)
    # The PC build resolves the PSX SDK headers from psyz (via the psyz target's
    # PUBLIC include dir), so include/psxsdk is intentionally left off the path.
    target_include_directories(${target} PRIVATE include src/pc)
    target_compile_definitions(${target} PRIVATE SKIP_ASM=1 NON_MATCHINGS FF7_STR PLATFORM_PSYZ)
    target_compile_options(${target} PRIVATE
        -Wa,-I${CMAKE_CURRENT_SOURCE_DIR}
        -Wa,-I${CMAKE_CURRENT_SOURCE_DIR}/include
        -fcommon
        -Wno-implicit-function-declaration
        -Wno-int-conversion
        -Wno-return-mismatch
        -Wno-incompatible-pointer-types
        -Wno-builtin-declaration-mismatch
        -Werror=return-local-addr
        -Werror=sizeof-array-argument
        -Werror=switch-bool
        -Werror=unused-result
        -Werror=pointer-compare
        -Werror=div-by-zero
        -Werror=overflow
        -Werror=shift-count-negative
        -Werror=shift-count-overflow
        -Werror=discarded-qualifiers
        -Werror=stringop-overflow
        -Werror=stringop-overread
        -Werror=switch-outside-range
        -Werror=switch-unreachable
    )
    if(N64)
        # The decomp reads the same memory through different types; GCC must not assume they never overlap.
        target_compile_options(${target} PRIVATE -G 0 -Wno-error=stringop-overflow -Wno-error=stringop-overread -fno-strict-aliasing)
    endif()
    # Opt-in AddressSanitizer for the PC build: cmake -B build/pc -DFF7_ASAN=ON
    if(FF7_ASAN)
        target_compile_options(${target} PRIVATE -fsanitize=address -fno-omit-frame-pointer -g)
        target_link_options(${target} PRIVATE -fsanitize=address)
    endif()
endfunction()

option(FF7_ASAN "Build the PC executable with AddressSanitizer" OFF)

add_executable(${PROJECT_NAME}
    ${FF7_STR_PSYZ} ${FF7_STR_MAIN} ${FF7_STR_MENU} ${FF7_STR_MISC}
    ${FF7_STR_FIELD} ${FF7_STR_BATTLE} ${FF7_STR_WORLD})
ff7_configure(${PROJECT_NAME})
# The minigames read two GTE tables of main's Psy-Q code by name. PSY-Z keeps
# its own copies static, so the build takes them from the PS1 executable.
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/sdk_tables.c
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/native/sdk-tables.py
        ${CMAKE_CURRENT_SOURCE_DIR}/disks/us/SCUS_941.63
        ${CMAKE_CURRENT_SOURCE_DIR}/config/symbols.main.us.txt
        ${CMAKE_CURRENT_BINARY_DIR}/sdk_tables.c
        LIBGTE_CSTBL_rcossin_tbl LIBGTE_RATAN_ratan_tbl
    DEPENDS tools/native/sdk-tables.py config/symbols.main.us.txt
)
target_sources(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/sdk_tables.c)
# FF7_OT_CHECK (src/pc/otcheck.c) checks each ordering table before PSY-Z draws it
target_link_options(${PROJECT_NAME} PRIVATE -Wl,--wrap=DrawOTag)
# FF7_SOFT_RASTER (src/pc/softraster.c) passes each renderer call of libgpu.c
# to PSY-Z's software rasteriser as well
if(NOT N64)
foreach(call Reset SetTexpageMode SetTextureWindow SetAreaStart SetAreaEnd SetOffset
        SetHorizontalGrid SetMask ClearImage LoadImage StoreImage MoveImage ResetBuffer
        FlushBuffer PushPrim)
    target_link_options(${PROJECT_NAME} PRIVATE -Wl,--wrap=Draw_${call})
endforeach()
endif()

add_library(${PROJECT_NAME}_lib
    ${FF7_STR_MAIN} ${FF7_STR_MENU} ${FF7_STR_MISC} ${FF7_STR_BATTLE}
    ${FF7_STR_FIELD} ${FF7_STR_WORLD} ${FF7_STR_MAGIC})
set_target_properties(${PROJECT_NAME}_lib PROPERTIES OUTPUT_NAME ${PROJECT_NAME})
ff7_configure(${PROJECT_NAME}_lib)
