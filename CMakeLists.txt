cmake_minimum_required(VERSION 3.22)

# sdkconfig.defaults does not override a value already written into the build
# sdkconfig. Cloudflare's HTTP 101 headers need 4096; a tree left at 1024
# keeps failing "Header size exceeded buffer size". idf.py's -DSDKCONFIG path
# is relative to the project, while cmake's working directory is the build
# dir, so try both.
set(_grokchan_sdk_candidates "")
if(SDKCONFIG)
    list(APPEND _grokchan_sdk_candidates "${SDKCONFIG}")
    if(NOT IS_ABSOLUTE "${SDKCONFIG}")
        list(APPEND _grokchan_sdk_candidates "${CMAKE_CURRENT_SOURCE_DIR}/${SDKCONFIG}")
    endif()
endif()
if(CMAKE_BINARY_DIR)
    list(APPEND _grokchan_sdk_candidates "${CMAKE_BINARY_DIR}/sdkconfig")
endif()
list(APPEND _grokchan_sdk_candidates "${CMAKE_CURRENT_SOURCE_DIR}/build-cores3/sdkconfig")
list(APPEND _grokchan_sdk_candidates "${CMAKE_CURRENT_SOURCE_DIR}/build-atoms3/sdkconfig")
list(APPEND _grokchan_sdk_candidates "${CMAKE_CURRENT_SOURCE_DIR}/build-atoms3r/sdkconfig")
list(APPEND _grokchan_sdk_candidates "${CMAKE_CURRENT_SOURCE_DIR}/build-stopwatch/sdkconfig")
list(APPEND _grokchan_sdk_candidates "${CMAKE_CURRENT_SOURCE_DIR}/sdkconfig")
set(_grokchan_sdk_seen "")
foreach(_grokchan_sdk IN LISTS _grokchan_sdk_candidates)
    if(_grokchan_sdk IN_LIST _grokchan_sdk_seen)
        continue()
    endif()
    list(APPEND _grokchan_sdk_seen "${_grokchan_sdk}")
    if(NOT EXISTS "${_grokchan_sdk}")
        continue()
    endif()
    file(READ "${_grokchan_sdk}" _grokchan_sdkconfig)
    if(_grokchan_sdkconfig MATCHES "CONFIG_WS_BUFFER_SIZE=([0-9]+)")
        if(CMAKE_MATCH_1 LESS 4096)
            string(REGEX REPLACE "CONFIG_WS_BUFFER_SIZE=[0-9]+" "CONFIG_WS_BUFFER_SIZE=4096"
                   _grokchan_sdkconfig "${_grokchan_sdkconfig}")
            file(WRITE "${_grokchan_sdk}" "${_grokchan_sdkconfig}")
            message(STATUS "Raised CONFIG_WS_BUFFER_SIZE from ${CMAKE_MATCH_1} to 4096 in ${_grokchan_sdk}")
        endif()
    else()
        file(APPEND "${_grokchan_sdk}" "\nCONFIG_WS_BUFFER_SIZE=4096\n")
        message(STATUS "Appended CONFIG_WS_BUFFER_SIZE=4096 to ${_grokchan_sdk}")
    endif()
endforeach()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(stackchan_idf)

# Render-hot submodule: keep -O2 under the global -Os (OTA size budget).
idf_component_get_property(_m5gfx_lib M5GFX COMPONENT_LIB)
if(_m5gfx_lib)
    target_compile_options(${_m5gfx_lib} PRIVATE -O2)
endif()
