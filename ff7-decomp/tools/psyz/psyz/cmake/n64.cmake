set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR mips)

set(N64_INST "$ENV{N64_INST}" CACHE PATH "Path to libdragon N64_INST")
if(NOT N64_INST)
    get_filename_component(N64_INST "${CMAKE_CURRENT_LIST_DIR}/../../../../../n64_inst" ABSOLUTE)
endif()

set(CMAKE_C_COMPILER "${N64_INST}/bin/mips64-elf-gcc")
set(CMAKE_CXX_COMPILER "${N64_INST}/bin/mips64-elf-g++")
set(CMAKE_ASM_COMPILER "${N64_INST}/bin/mips64-elf-gcc")
set(CMAKE_AR "${N64_INST}/bin/mips64-elf-gcc-ar")
set(CMAKE_RANLIB "${N64_INST}/bin/mips64-elf-gcc-ranlib")
set(CMAKE_LINKER "${N64_INST}/bin/mips64-elf-ld")

set(N64_INCLUDEDIR "${N64_INST}/mips64-elf/include")
set(N64_LIBDIR "${N64_INST}/mips64-elf/lib")

set(N64_COMMON_FLAGS "-march=vr4300 -mtune=vr4300 -mabi=o64 -DN64=1 -DLIBDRAGON_PREVIEW=2 -I${N64_INCLUDEDIR}/newlib_overrides -I${N64_INCLUDEDIR} -include ktls.h -falign-functions=32 -ffunction-sections -fdata-sections -O2 -g")

set(CMAKE_C_FLAGS_INIT "${N64_COMMON_FLAGS}")
set(CMAKE_CXX_FLAGS_INIT "${N64_COMMON_FLAGS}")
set(CMAKE_ASM_FLAGS_INIT "-march=vr4300 -mtune=vr4300 -mabi=o64 -DN64=1 -DLIBDRAGON_PREVIEW=2 -I${N64_INCLUDEDIR}")

set(N64 1 CACHE BOOL "Target Nintendo 64 (libdragon)")
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
