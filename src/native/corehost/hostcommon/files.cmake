# Licensed to the .NET Foundation under one or more agreements.
# The .NET Foundation licenses this file to you under the MIT license.

# Include directories
include_directories(${CMAKE_CURRENT_LIST_DIR}/../fxr)

# yyjson features the host doesn't use. Numbers are read as raw text, json_parser
# writes JSON itself and blanks out comments before parsing, so neither fast
# floating-point conversion, the writer nor the non-standard extensions are needed.
add_compile_definitions(
    YYJSON_DISABLE_INCR_READER=1
    YYJSON_DISABLE_FILE=1
    YYJSON_DISABLE_UTILS=1
    YYJSON_DISABLE_FAST_FP_CONV=1
    YYJSON_DISABLE_WRITER=1
    YYJSON_DISABLE_NON_STANDARD=1)

set_source_files_properties(${CLR_SRC_NATIVE_DIR}/external/yyjson/yyjson.c PROPERTIES
    COMPILE_OPTIONS $<$<CONFIG:Release>:$<IF:$<C_COMPILER_ID:MSVC>,/O1,-Os>>)

# CMake does not recommend using globbing since it messes with the freshness checks
list(APPEND SOURCES
    ${CLR_SRC_NATIVE_DIR}/external/yyjson/yyjson.c
    ${CMAKE_CURRENT_LIST_DIR}/../json_parser.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../host_startup_info.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../roll_forward_option.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../fx_definition.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../fx_reference.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../version_compatibility_range.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../runtime_config.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../bundle/info.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../bundle/reader.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../bundle/header.cpp
)

list(APPEND HEADERS
    ${CMAKE_CURRENT_LIST_DIR}/../json_parser.h
    ${CMAKE_CURRENT_LIST_DIR}/../host_startup_info.h
    ${CMAKE_CURRENT_LIST_DIR}/../roll_forward_option.h
    ${CMAKE_CURRENT_LIST_DIR}/../fx_definition.h
    ${CMAKE_CURRENT_LIST_DIR}/../fx_reference.h
    ${CMAKE_CURRENT_LIST_DIR}/../hostmisc/fx_ver.h
    ${CMAKE_CURRENT_LIST_DIR}/../version_compatibility_range.h
    ${CMAKE_CURRENT_LIST_DIR}/../runtime_config.h
    ${CMAKE_CURRENT_LIST_DIR}/../bundle/info.h
    ${CMAKE_CURRENT_LIST_DIR}/../bundle/reader.h
    ${CMAKE_CURRENT_LIST_DIR}/../bundle/header.h
)
