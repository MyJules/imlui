# The link-map check of the optional features (tests/CMakeLists.txt, feature_isolation.link_map): the map of a program
# linked without the feature (ABSENT) has none of PATTERNS, the map of one linked with it (PRESENT, the control) has
# each, so a pattern that stopped matching the feature's symbols fails the check instead of letting it pass. PATTERNS:
# the feature's namespaces as the ABIs mangle them, comma-separated; a map has to contain one of the ABIs' spellings.
#
#   cmake -DABSENT=<map> -DPRESENT=<map> -DPATTERNS=<text>,... -P link_map_check.cmake
string(REPLACE "," ";" patterns "${PATTERNS}")
foreach(map IN ITEMS ${ABSENT} ${PRESENT})
    if(NOT EXISTS ${map})
        message(FATAL_ERROR "no link map ${map}: is the program built?")
    endif()
endforeach()
file(READ ${ABSENT} absent)
file(READ ${PRESENT} present)
# GNU ld's map starts with the sections it left out: only what follows this line is in the program.
foreach(map IN ITEMS absent present)
    string(FIND "${${map}}" "\nLinker script and memory map" at)
    if(NOT at EQUAL -1)
        string(SUBSTRING "${${map}}" ${at} -1 ${map})
    endif()
endforeach()
set(matched OFF)
foreach(pattern IN LISTS patterns)
    string(FIND "${absent}" "${pattern}" at)
    if(NOT at EQUAL -1)
        string(SUBSTRING "${absent}" ${at} 200 context)
        message(FATAL_ERROR "${ABSENT} has the feature's '${pattern}' (a program without the feature links its code): "
                            "...${context}")
    endif()
    string(FIND "${present}" "${pattern}" at)
    if(NOT at EQUAL -1)
        set(matched ON)
    endif()
endforeach()
if(NOT matched)
    message(FATAL_ERROR "${PRESENT}, a program linked with the feature, has none of '${PATTERNS}': the patterns no "
                        "longer find the feature's symbols")
endif()
message("link maps: ${ABSENT} has none of '${PATTERNS}', ${PRESENT} has them")
