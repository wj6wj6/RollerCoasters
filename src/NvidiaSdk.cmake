# Finds one of NVIDIA's SDKs (NGX, Streamline), which are not in the repository:
# a new git worktree has none of its own, and must not quietly build a game
# without DLSS while the main checkout has them. tests/NvidiaSdkCheck.cmake
# checks this file.
#
#   find_nvidia_sdk(<result> <variable> <folder> <file>...)
#
# Sets <result> to the first folder that holds every <file>, or to "":
#   1. the cache variable <variable>, where it names another folder than 3.
#   2. the environment variable <variable>
#   3. out/<folder> of this checkout, the cache variable's default
#   4. in a linked git worktree, out/<folder> of the main checkout
# An empty cache variable turns the SDK off.
function(find_nvidia_sdk result variable folder)
    set(${result} "" PARENT_SCOPE)
    if("${${variable}}" STREQUAL "")
        message(STATUS "${variable} is empty: building without it")
        return()
    endif()
    set(own "${PROJECT_SOURCE_DIR}/out/${folder}")
    set(candidates "$ENV{${variable}}" "${own}")
    # A linked worktree's .git is a file: "gitdir: <main>/.git/worktrees/<name>"
    if(EXISTS "${PROJECT_SOURCE_DIR}/.git" AND NOT IS_DIRECTORY "${PROJECT_SOURCE_DIR}/.git")
        file(READ "${PROJECT_SOURCE_DIR}/.git" link)
        if(link MATCHES "gitdir: ([^\r\n]+)[/\\\\]\\.git[/\\\\]worktrees[/\\\\]")
            list(APPEND candidates "${CMAKE_MATCH_1}/out/${folder}")
        endif()
    endif()
    if(NOT "${${variable}}" STREQUAL own)
        list(PREPEND candidates "${${variable}}")
    endif()
    set(roots "")
    foreach(root IN LISTS candidates)
        if(NOT root STREQUAL "")
            # (absolute: the copies after the build run in the build folder)
            file(TO_CMAKE_PATH "${root}" root)
            get_filename_component(root "${root}" ABSOLUTE BASE_DIR "${PROJECT_SOURCE_DIR}")
            list(APPEND roots "${root}")
        endif()
    endforeach()
    list(REMOVE_DUPLICATES roots)
    foreach(root IN LISTS roots)
        set(complete ON)
        foreach(file IN LISTS ARGN)
            if(NOT EXISTS "${root}/${file}")
                set(complete OFF)
            endif()
        endforeach()
        if(complete)
            message(STATUS "${variable}: using ${root}")
            set(${result} "${root}" PARENT_SCOPE)
            return()
        endif()
    endforeach()
    list(JOIN roots "\n  " searched)
    message(WARNING "No complete SDK for ${variable}: the game is built without what it "
        "provides (ngx: DLSS, sl: Frame Generation). See docs/operations.md. Searched:\n  ${searched}")
endfunction()
