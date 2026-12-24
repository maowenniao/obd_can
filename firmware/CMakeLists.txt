cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED PROJECT_VER OR "${PROJECT_VER}" STREQUAL "")
    if(DEFINED ENV{PROJECT_VER} AND NOT "$ENV{PROJECT_VER}" STREQUAL "")
        set(PROJECT_VER "$ENV{PROJECT_VER}")
    else()
        file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/version.txt" _koleos_base_ver LIMIT_COUNT 1)
        string(STRIP "${_koleos_base_ver}" _koleos_base_ver)
        find_package(Git QUIET)
        if(GIT_FOUND)
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" describe --tags --exact-match --match "v[0-9]*"
                WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
                RESULT_VARIABLE _git_tag_rc
                OUTPUT_VARIABLE _git_tag
                ERROR_QUIET
                OUTPUT_STRIP_TRAILING_WHITESPACE
            )
            if(_git_tag_rc EQUAL 0 AND NOT "${_git_tag}" STREQUAL "")
                string(REGEX REPLACE "^[vV]" "" PROJECT_VER "${_git_tag}")
            else()
                execute_process(
                    COMMAND "${GIT_EXECUTABLE}" rev-parse --short=7 HEAD
                    WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
                    RESULT_VARIABLE _git_sha_rc
                    OUTPUT_VARIABLE _git_sha
                    ERROR_QUIET
                    OUTPUT_STRIP_TRAILING_WHITESPACE
                )
                if(_git_sha_rc EQUAL 0 AND NOT "${_git_sha}" STREQUAL "")
                    set(PROJECT_VER "${_koleos_base_ver}+${_git_sha}")
                else()
                    set(PROJECT_VER "${_koleos_base_ver}")
                endif()
            endif()
        else()
            set(PROJECT_VER "${_koleos_base_ver}")
        endif()
    endif()
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(koleos_obd_gauge)
