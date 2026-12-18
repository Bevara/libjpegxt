cmake_minimum_required(VERSION 3.7)
project(Filters)

include(filters.cmake)

add_definitions(-fpic)

SET(LIBJPEGXT_SRC
        ${CMAKE_CURRENT_SOURCE_DIR}/dec_jxt.c
        ${CMAKE_CURRENT_SOURCE_DIR}/jxt_decode.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/jxt_stubs.c
)

# libjpeg-xt reports its errors with setjmp/longjmp. With SUPPORT_LONGJMP=wasm,
# when compiling as when linking, and the two objects of libruntime.a that
# implement it, all of it stays in the module: the solvers export nothing for
# it. libruntime.a also has libc++abi's implementation of dynamic_cast, which
# the library relies on and mm_solver_minimal_1.0.1 does not export, with the
# type_info classes it needs. -Bsymbolic keeps the module on its own symbols when the solver has some
# of the same name.
SET(LIBJPEGXT_LIBS
        ${CMAKE_CURRENT_SOURCE_DIR}/lib/libjpeg.a
        ${CMAKE_CURRENT_SOURCE_DIR}/lib/libruntime.a
)

# include/jpeg-xt holds the library's public headers, and the autoconfig.h
# that its configure wrote for emscripten: the types must be those it was
# built with
SET(LIBJPEGXT_INC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/include/jpeg-xt
)

set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/jxt_decode.cpp PROPERTIES COMPILE_FLAGS "-DUSE_AUTOCONF -fno-exceptions -sSUPPORT_LONGJMP=wasm")
set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/jxt_stubs.c PROPERTIES COMPILE_FLAGS "-fno-builtin")

add_filter(libjpegxt
        "${LIBJPEGXT_SRC}"
        "${LIBJPEGXT_LIBS}"
        []
        ""
        "${LIBJPEGXT_INC}"
        "-s SUPPORT_LONGJMP=wasm -Wl,-Bsymbolic"
        "1")
