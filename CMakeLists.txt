cmake_minimum_required(VERSION 3.20)

project(beize
    VERSION 0.0.1
    DESCRIPTION "Beize Script"
    LANGUAGES C
)

option(BEIZE_BUILD_SHARED "Build shared library" OFF)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

file(GLOB_RECURSE BEIZE_SOURCES
    src/common/*.c
    src/compiler/*.c
    src/vm/*.c
)

file(GLOB_RECURSE BEIZE_CLI_SOURCES
    src/cli/*.c
)

if(BEIZE_BUILD_SHARED)
    add_library(beize SHARED ${BEIZE_SOURCES})
else()
    add_library(beize STATIC ${BEIZE_SOURCES})
endif()

target_include_directories(beize
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_options(beize PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

add_executable(beize_cli ${BEIZE_CLI_SOURCES})

target_link_libraries(beize_cli PRIVATE beize)

include(CTest)

if(BUILD_TESTING)
    find_package(Threads REQUIRED)

    add_executable(beize_test_compiler tests/test_compiler.c)
    target_link_libraries(beize_test_compiler PRIVATE beize Threads::Threads)
    target_compile_options(beize_test_compiler PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    add_test(NAME compiler_tests COMMAND beize_test_compiler)

    add_executable(beize_test_vm tests/test_vm.c)
    target_link_libraries(beize_test_vm PRIVATE beize)
    target_compile_options(beize_test_vm PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    add_test(NAME vm_tests COMMAND beize_test_vm)

    add_test(NAME cli_dev_full
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cli_dev_full.sh $<TARGET_FILE:beize_cli>
    )

    add_test(NAME cli_closed_pipe
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cli_closed_pipe.sh $<TARGET_FILE:beize_cli>
    )

    add_test(NAME cli_run
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cli_run.sh $<TARGET_FILE:beize_cli>
    )

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
        add_executable(beize_test_allocator_probe tests/test_allocator_probe.c ${BEIZE_SOURCES})
        target_include_directories(beize_test_allocator_probe PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
        )
        target_compile_options(beize_test_allocator_probe PRIVATE
            -Wall
            -Wextra
            -Wpedantic
        )
        target_link_options(beize_test_allocator_probe PRIVATE
            -Wl,--wrap=malloc
            -Wl,--wrap=realloc
            -Wl,--wrap=free
        )
        add_test(NAME allocator_probe COMMAND beize_test_allocator_probe)
    endif()
endif()

include(GNUInstallDirs)

install(TARGETS beize
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(DIRECTORY include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
