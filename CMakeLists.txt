# ----------------------------------------------------------------------------
#   CMake build for v32cs, the C# to C translator for v32cc
#
#   Laid out after the CMake builds of the other v32 tools (v32lua, v32as,
#   MEDIAtoVIRCON). It is an ALTERNATIVE to the base Makefile, which keeps
#   working as before (`make`, `make check`, `make sysinstall`, ...); the two
#   never share build products. Build out of tree, and NOT in ./build (the
#   Makefile's objects are there and its `make clean` removes it).
#
#       cmake -S . -B build-cmake   (MSYS2/MinGW: add -G "MSYS Makefiles")
#       cmake --build build-cmake
#       ctest --test-dir build-cmake        (see the tests below)
#       cmake --install build-cmake         (may need sudo / an elevated shell)
#       cmake --build build-cmake --target uninstall
#       cpack --config build-cmake/CPackConfig.cmake
#                                           (.tar.gz and .deb, or .zip on Windows)
#
#   Default install locations (as for `make sysinstall`):
#
#       Linux / macOS: /usr/local/bin/v32cs
#                      /usr/local/Vircon32/v32tools/include/v32cs/  csrt.h, csrt.c, System.cs, ... (the run time)
#                      /usr/local/Vircon32/v32tools/docs/v32cs/     README.md, CHANGELOG.md, LICENSE, docs/USAGE.md, docs/SUBSET.md
#                      /usr/local/share/man/man1/v32cs.1
#                      the Spanish and French documents beside the English ones (README.es.md,
#                      docs/USAGE.fr.md ...) and the pages in share/man/es/man1, share/man/fr/man1
#       Windows      : <Program Files>/Vircon32/v32tools/v32cs.exe
#                      <Program Files>/Vircon32/v32tools/include/v32cs/
#                      <Program Files>/Vircon32/v32tools/docs/v32cs/  (documents, man/man1/v32cs.1)
#
#   Change the root with -DCMAKE_INSTALL_PREFIX=<dir> (or `cmake --install
#   ... --prefix <dir>`; DESTDIR works). v32cs finds its run time beside
#   itself in either layout (include/v32cs, ../Vircon32/v32tools/include/
#   v32cs), so a moved tree keeps working; the configured folder is also
#   compiled in (V32CS_LIBDIR) as the last place to look.
#
#   Tests: `version`, `translate` (a sample to C) and `mancheck` (English,
#   Spanish, French) always, `checki18n` when python3 is found; the
#   full suite (tests/run.sh: every test and sample compiled, assembled and
#   run in v32sim) only when v32cc, v32as, v32sim and python3 are found
#   (PATH, or -DV32CC=... -DV32AS=... -DV32SIM=...; the environment
#   variables of the same names work too; inside v32tools the sibling
#   tools' builds are found as well).
# ----------------------------------------------------------------------------

cmake_minimum_required(VERSION 3.13...3.31)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR "v32cs: in-source CMake builds are not supported "
        "(they would overwrite the Makefile): cmake -S . -B build-cmake")
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# version: the single source is V32CS_VERSION in inc/v32cs.h
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/inc/v32cs.h" V32CS_LINE
     REGEX "^#define[ \t]+V32CS_VERSION[ \t]+\"[^\"]*\"")
string(REGEX REPLACE "^#define[ \t]+V32CS_VERSION[ \t]+\"([^\"]*)\".*" "\\1" V32CS_VERSION "${V32CS_LINE}")
if(NOT V32CS_VERSION)
    message(FATAL_ERROR "v32cs: could not read V32CS_VERSION from inc/v32cs.h")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
             "${CMAKE_CURRENT_SOURCE_DIR}/inc/v32cs.h")
if(V32CS_VERSION MATCHES "^([0-9][0-9][0-9][0-9])([0-9][0-9])([0-9][0-9])")
    set(V32CS_NUMERIC "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.${CMAKE_MATCH_3}")
else()
    set(V32CS_NUMERIC "0.0.0")
endif()

project(v32cs VERSION ${V32CS_NUMERIC}
        DESCRIPTION "A subset of C# for the Vircon32 console, translated to C for v32cc"
        HOMEPAGE_URL "https://github.com/wedge1020/v32cs"
        LANGUAGES C)

if(MSVC)
    message(FATAL_ERROR "v32cs: build with GCC or Clang (on Windows: MSYS2 + MinGW-w64)")
endif()

if(WIN32 AND CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    get_filename_component(V32CS_PF "${CMAKE_INSTALL_PREFIX}" DIRECTORY)
    set(CMAKE_INSTALL_PREFIX "${V32CS_PF}/Vircon32" CACHE PATH "Install prefix" FORCE)
endif()
include(GNUInstallDirs)
if(WIN32)
    set(V32CS_TOOLS_ROOT "v32tools")
    set(V32CS_BINDIR "v32tools")
    set(V32CS_MANDIR "v32tools/docs/v32cs/man")
else()
    set(V32CS_TOOLS_ROOT "Vircon32/v32tools")
    set(V32CS_BINDIR "${CMAKE_INSTALL_BINDIR}")
    set(V32CS_MANDIR "${CMAKE_INSTALL_MANDIR}")
endif()
set(V32CS_LIBDIR "${V32CS_TOOLS_ROOT}/include/v32cs")
set(V32CS_DOCDIR "${V32CS_TOOLS_ROOT}/docs/v32cs")

add_executable(v32cs
    src/util.c src/lex.c src/parse.c src/sema.c src/expr.c src/emit.c src/scripts.c src/main.c)
set_target_properties(v32cs PROPERTIES
    C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS ON)
target_include_directories(v32cs PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/inc")
target_compile_options(v32cs PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers)
target_compile_definitions(v32cs PRIVATE
    "V32CS_LIBDIR=\"${CMAKE_INSTALL_PREFIX}/${V32CS_LIBDIR}\"")
if(UNIX)
    target_link_libraries(v32cs PRIVATE m)
endif()

message(STATUS "******** v32cs ********")
message(STATUS "Version: ${V32CS_VERSION}")
message(STATUS "Install prefix: ${CMAKE_INSTALL_PREFIX} (translator in ${V32CS_BINDIR}, run time in ${V32CS_LIBDIR})")

install(TARGETS v32cs RUNTIME DESTINATION "${V32CS_BINDIR}")
install(FILES lib/v32cs/csrt.h lib/v32cs/csrt.c lib/v32cs/System.cs lib/v32cs/Collections.cs lib/v32cs/Vircon32.cs DESTINATION "${V32CS_LIBDIR}")
install(FILES man/man1/v32cs.1 DESTINATION "${V32CS_MANDIR}/man1")
# the translations: the Spanish and French pages in the manual's per-language trees (es/man1,
# fr/man1), the documents beside the English ones (make install picks one language with DEST_LANG)
foreach(lang es fr)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/man/${lang}/man1/v32cs.1")
        install(FILES man/${lang}/man1/v32cs.1 DESTINATION "${V32CS_MANDIR}/${lang}/man1")
    endif()
endforeach()
file(GLOB V32CS_TR_README CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/README.es.md" "${CMAKE_CURRENT_SOURCE_DIR}/README.fr.md")
file(GLOB V32CS_TR_DOCS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/docs/*.es.md" "${CMAKE_CURRENT_SOURCE_DIR}/docs/*.fr.md")
if(V32CS_TR_README)
    install(FILES ${V32CS_TR_README} DESTINATION "${V32CS_DOCDIR}")
endif()
if(V32CS_TR_DOCS)
    install(FILES ${V32CS_TR_DOCS} DESTINATION "${V32CS_DOCDIR}/docs")
endif()
install(FILES README.md CHANGELOG.md LICENSE DESTINATION "${V32CS_DOCDIR}")
install(FILES docs/USAGE.md docs/SUBSET.md DESTINATION "${V32CS_DOCDIR}/docs")

if(NOT TARGET uninstall)
    configure_file(cmake/cmake_uninstall.cmake.in
                   "${CMAKE_CURRENT_BINARY_DIR}/cmake_uninstall.cmake" @ONLY)
    add_custom_target(uninstall
        COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_BINARY_DIR}/cmake_uninstall.cmake")
endif()

option(BUILD_TESTING "Define the ctest tests" ON)
if(BUILD_TESTING)
    enable_testing()
    add_test(NAME version COMMAND v32cs --version)
    set_tests_properties(version PROPERTIES PASS_REGULAR_EXPRESSION "^v32cs ${V32CS_VERSION}")
    # the run time it finds from the build tree: the source tree's (V32CS_LIB names it)
    add_test(NAME translate
             COMMAND v32cs "${CMAKE_CURRENT_SOURCE_DIR}/samples/hello.cs"
                     -o "${CMAKE_CURRENT_BINARY_DIR}/hello.c")
    find_program(V32CS_SH NAMES sh bash)
    if(V32CS_SH)
        add_test(NAME mancheck COMMAND "${V32CS_SH}"
                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/mancheck.sh"
                 "${CMAKE_CURRENT_SOURCE_DIR}/man/man1/v32cs.1")
        foreach(lang es fr)
            if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/man/${lang}/man1/v32cs.1")
                add_test(NAME mancheck_${lang} COMMAND "${V32CS_SH}"
                         "${CMAKE_CURRENT_SOURCE_DIR}/tests/mancheck.sh"
                         "${CMAKE_CURRENT_SOURCE_DIR}/man/${lang}/man1/v32cs.1")
            endif()
        endforeach()
    endif()
    # the full suite needs the Vircon32 toolchain: v32cc, v32as, v32sim (and python3)
    foreach(tool V32CC V32AS V32SIM)
        string(TOLOWER "${tool}" name)
        if(NOT ${tool} AND DEFINED ENV{${tool}})
            set(${tool} "$ENV{${tool}}")
        endif()
        if(NOT ${tool})
            # the sibling tools as v32tools lays them out, then PATH: tools/<name> built with
            # make (bin/), or with v32tools' CMake backend (build/cmake/<name>, beside this tree)
            find_program(${tool} NAMES ${name}
                         HINTS "${CMAKE_CURRENT_SOURCE_DIR}/../${name}/bin"
                               "${CMAKE_CURRENT_BINARY_DIR}/../${name}"
                               "${CMAKE_CURRENT_BINARY_DIR}/../${name}/bin")
        endif()
    endforeach()
    find_program(V32CS_PYTHON NAMES python3)
    if(V32CS_PYTHON)
        # the Spanish and French pages keep pace with the English ones
        add_test(NAME checki18n COMMAND "${V32CS_PYTHON}" -I
                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/checki18n.py" "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
    if(V32CS_SH AND V32CC AND V32AS AND V32SIM AND V32CS_PYTHON)
        add_test(NAME regression COMMAND "${V32CS_SH}"
                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/run.sh" "$<TARGET_FILE:v32cs>")
        set_tests_properties(regression PROPERTIES
            ENVIRONMENT "V32CC=${V32CC};V32AS=${V32AS};V32SIM=${V32SIM};V32CS_LIB=${CMAKE_CURRENT_SOURCE_DIR}/lib/v32cs")
        message(STATUS "Full test suite: v32cc ${V32CC}, v32as ${V32AS}, v32sim ${V32SIM}")
    else()
        message(STATUS "Full test suite: off (it needs v32cc, v32as, v32sim and python3)")
    endif()
    set_tests_properties(translate PROPERTIES
        ENVIRONMENT "V32CS_LIB=${CMAKE_CURRENT_SOURCE_DIR}/lib/v32cs")
endif()

set(CPACK_PACKAGE_NAME "v32cs")
set(CPACK_PACKAGE_VENDOR "Matthew Haas")
set(CPACK_PACKAGE_CONTACT "Matthew Haas")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/wedge1020/v32cs")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
string(TOLOWER "${CMAKE_SYSTEM_NAME}" V32CS_OS)
set(CPACK_PACKAGE_FILE_NAME "v32cs-${V32CS_VERSION}-${V32CS_OS}-${CMAKE_SYSTEM_PROCESSOR}")
if(WIN32)
    set(CPACK_GENERATOR "ZIP")
elseif(V32CS_OS STREQUAL "linux")
    set(CPACK_GENERATOR "TGZ;DEB")
    set(CPACK_DEBIAN_PACKAGE_NAME "v32cs")   # Debian package names are lower case
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
else()
    set(CPACK_GENERATOR "TGZ")
endif()
include(CPack)
