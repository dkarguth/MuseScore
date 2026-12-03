# SPDX-License-Identifier: GPL-3.0-only
#
# Gives the composer a new build number (shown in Help > About): adds one to the counter
# in COUNTER, then writes OUT with it and the date and time.
#
#   cmake -DCOUNTER=file -DOUT=buildnumber.cpp -P buildnumber.cmake

set(number 0)
if(EXISTS "${COUNTER}")
    file(READ "${COUNTER}" number)
    string(STRIP "${number}" number)
endif()
if(NOT number MATCHES "^[0-9]+$")
    set(number 0)
endif()
math(EXPR number "${number} + 1")
file(WRITE "${COUNTER}" "${number}\n")
string(TIMESTAMP built "%Y-%m-%d %H:%M")
file(WRITE "${OUT}" "// Made by buildnumber.cmake at each build of the composer\n"
                    "extern const int COMPOSER_BUILD = ${number};\n"
                    "extern const char* const COMPOSER_BUILT = \"${built}\";\n")
