# ---------------------------------------------------------------------------
# Board selection guard for the furi_hal component.
#
# furi_hal/CMakeLists.txt emits -DBOARD_INCLUDE="board_${FLIPPER_BOARD}.h" and
# defaults FLIPPER_BOARD to waveshare_c6_1.9 when it is not passed on the
# command line. boards/board.h has the same fallback for translation units
# that never see BOARD_INCLUDE. Nothing checked that the selected board header
# belongs to the configured IDF_TARGET, so a stale/forgotten -DFLIPPER_BOARD
# silently produced a firmware that boots with another board's pin map -- and
# every edited pin macro in the intended board header "looked ignored".
#
# Resolve the header, read BOARD_TARGET out of it, compare with IDF_TARGET and
# print the available boards when they disagree. FURI_HAL_BOARD_DIR is set by
# the including CMakeLists.txt; the default keeps this file runnable standalone
# with `cmake -P` for testing.
# ---------------------------------------------------------------------------

if(NOT DEFINED FURI_HAL_BOARD_DIR)
    set(FURI_HAL_BOARD_DIR "${CMAKE_CURRENT_LIST_DIR}/../boards")
endif()

# IDF runs every component CMakeLists.txt twice: once inside a cache-less
# early-expansion subprocess (script component_get_requirements.cmake, which
# only collects component requirements and cannot see -DFLIPPER_BOARD at all --
# there FLIPPER_BOARD is always the default from furi_hal/CMakeLists.txt), and
# once in the real configure pass where the -D value applies. Only the real
# pass compiles anything, so enforce the board/chip match there and stay out
# of the way during early expansion.
if(CMAKE_BUILD_EARLY_EXPANSION)
    return()
endif()

# Available boards as "<name> (<target>)" lines -- used by both error messages.
file(GLOB _furi_hal_board_headers RELATIVE "${FURI_HAL_BOARD_DIR}"
     "${FURI_HAL_BOARD_DIR}/board_*.h")
set(_furi_hal_board_list "")
foreach(_furi_hal_header IN LISTS _furi_hal_board_headers)
    file(STRINGS "${FURI_HAL_BOARD_DIR}/${_furi_hal_header}" _furi_hal_header_target_line
         REGEX "^[ \t]*#define[ \t]+BOARD_TARGET[ \t]+\"")
    string(REGEX REPLACE ".*\"([^\"]+)\".*" "\\1" _furi_hal_header_target
           "${_furi_hal_header_target_line}")
    # Strip prefix/suffix by hand: NAME_WE drops the longest extension, which
    # would collapse board_waveshare_c6_1.9.h and board_waveshare_c6_1.47.h
    # into the same "waveshare_c6_1" name.
    get_filename_component(_furi_hal_header_name "${_furi_hal_header}" NAME)
    string(REGEX REPLACE "^board_" "" _furi_hal_header_name "${_furi_hal_header_name}")
    string(REGEX REPLACE "\\.[^.]*$" "" _furi_hal_header_name "${_furi_hal_header_name}")
    string(APPEND _furi_hal_board_list
           "    ${_furi_hal_header_name} (${_furi_hal_header_target})\n")
endforeach()

set(_furi_hal_board_header "${FURI_HAL_BOARD_DIR}/board_${FLIPPER_BOARD}.h")

if(NOT EXISTS "${_furi_hal_board_header}")
    message(FATAL_ERROR
        "Unknown FLIPPER_BOARD '${FLIPPER_BOARD}': ${_furi_hal_board_header} not found.\n"
        "Available boards:\n${_furi_hal_board_list}"
        "Pass the board explicitly, e.g. -DFLIPPER_BOARD=lilygo_t_embed_cc1101")
endif()

file(STRINGS "${_furi_hal_board_header}" _furi_hal_board_target_line
     REGEX "^[ \t]*#define[ \t]+BOARD_TARGET[ \t]+\"")
string(REGEX REPLACE ".*\"([^\"]+)\".*" "\\1" _furi_hal_board_target
       "${_furi_hal_board_target_line}")

if(NOT _furi_hal_board_target)
    message(FATAL_ERROR
        "${_furi_hal_board_header} does not define BOARD_TARGET.\n"
        "Every board header must name the IDF target it belongs to, e.g.\n"
        "    #define BOARD_TARGET \"esp32s3\"")
endif()

if(IDF_TARGET AND NOT _furi_hal_board_target STREQUAL IDF_TARGET)
    message(FATAL_ERROR
        "Board/chip mismatch: FLIPPER_BOARD=${FLIPPER_BOARD} is an ${_furi_hal_board_target} "
        "board, but IDF_TARGET=${IDF_TARGET}.\n"
        "This image would boot with the pin map of boards/board_${FLIPPER_BOARD}.h instead of "
        "yours -- edited pins would appear to be ignored.\n"
        "Available boards:\n${_furi_hal_board_list}"
        "Either build the board you edited with its matching build directory, e.g.\n"
        "    idf.py -B build_t_embed -DFLIPPER_BOARD=lilygo_t_embed_cc1101 reconfigure build flash\n"
        "or switch this build directory to that board (drops only the cached board selection):\n"
        "    idf.py -B <build_dir> -DFLIPPER_BOARD=<board> reconfigure build")
endif()

message(STATUS "Board check: ${FLIPPER_BOARD} (${_furi_hal_board_target}) matches IDF_TARGET")

