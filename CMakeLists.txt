cmake_minimum_required(VERSION 3.20)
project(go64 C ASM)

set(KORAOS_SOURCE "" CACHE PATH "KoraOS checkout for an AArch64 EL0 build")
set(KORAOS_LIBC "" CACHE FILEPATH "KoraOS cross-built libkoraos_libc.a")

add_library(c64-core STATIC src/core.c)
target_include_directories(c64-core PUBLIC src)
target_include_directories(c64-core SYSTEM PUBLIC vendor/chips)
target_compile_options(c64-core PRIVATE -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections)
target_compile_features(c64-core PUBLIC c_std_11)

if(KORAOS_SOURCE)
    if(NOT EXISTS "${KORAOS_LIBC}")
        message(FATAL_ERROR "Set KORAOS_LIBC to the cross-built libc archive")
    endif()
    set(user "${KORAOS_SOURCE}/user")
    add_executable(go64 src/kora_main.c
        "${user}/libscreen/screen.c" "${user}/libk/syscall.S" "${user}/libk/mutex.c"
        "${user}/libk/job.c" "${user}/libk/heap.c")
    foreach(target IN ITEMS go64 c64-core)
        target_include_directories(${target} SYSTEM PRIVATE "${user}/libc/includes")
        target_compile_options(${target} PRIVATE -O2 -mcpu=cortex-a72 -ffreestanding
            -fno-builtin -fno-stack-protector -fPIE)
    endforeach()
    target_include_directories(go64 PRIVATE "${user}")
    target_compile_options(go64 PRIVATE -Wall -Wextra -Werror -Wframe-larger-than=2048)
    target_link_libraries(go64 PRIVATE c64-core "${KORAOS_LIBC}")
    target_link_options(go64 PRIVATE -nostdlib -fuse-ld=lld -Wl,-pie -Wl,-e,_start
        -Wl,--pack-dyn-relocs=none -Wl,-z,norelro -Wl,-z,noexecstack -Wl,-z,max-page-size=4096
        -Wl,-z,stack-size=131072 -Wl,--gc-sections)
    set_target_properties(go64 PROPERTIES SUFFIX .elf)
else()
    add_executable(go64-host tests/host.c)
    target_compile_options(go64-host PRIVATE -Wall -Wextra -Werror)
    target_link_libraries(go64-host PRIVATE c64-core m)
    enable_testing()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME boot-and-load
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures.py"
        "${CMAKE_CURRENT_BINARY_DIR}/fixtures" "$<TARGET_FILE:go64-host>")
endif()
