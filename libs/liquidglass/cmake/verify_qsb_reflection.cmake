# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Verifies that Qt's baked liquidglass.frag.qsb preserves the exact stage input, sampler,
# and UBO member names required by Qt Quick's ShaderEffect across OpenGL, Vulkan, Metal and D3D.

foreach(_var QSB QSB_FILE)
    if(NOT DEFINED ${_var} OR "${${_var}}" STREQUAL "")
        message(FATAL_ERROR "verify_qsb_reflection.cmake requires -D${_var}=...")
    endif()
endforeach()

execute_process(
    COMMAND "${QSB}" -d "${QSB_FILE}"
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _out
    ERROR_VARIABLE _err
)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "qsb -d failed (${_rc}) on ${QSB_FILE}:\n${_err}")
endif()

foreach(_needle
    "\"name\": \"qt_TexCoord0\""
    "\"name\": \"source\""
    "\"name\": \"qt_Matrix\""
    "\"name\": \"qt_Opacity\""
    "\"name\": \"itemSize\""
    "\"name\": \"glassRect\""
    "\"name\": \"edgeBend\""
)
    string(FIND "${_out}" "${_needle}" _pos)
    if(_pos EQUAL -1)
        message(FATAL_ERROR "Missing expected qsb reflection entry ${_needle} in ${QSB_FILE}:\n${_out}")
    endif()
endforeach()
