# Gaaju OpenFX plugin — Windows build (CUDA for NVIDIA GPUs, CPU otherwise).
# macOS builds with the Makefile instead.
#
#   build-windows.bat                 configure, build, and run the self-test (see WINDOWS.md)
#
# or by hand, from a "Developer PowerShell for VS 2022":
#   cmake -S . -B build-win -A x64
#   cmake --build build-win --config Release
#   ctest --test-dir build-win -C Release --output-on-failure
#   cmake --build build-win --config Release --target installer     build-win/dist/Gaaju-<version>-windows-x64.exe
#   cmake --build build-win --config Release --target release_zip   build-win/dist/Gaaju-<version>-windows-x64.zip
#   cmake --install build-win          (as administrator; Resolve closed)
#
# Options:
#   -DOFX_SDK=<path>                    an OpenFX SDK: Resolve's Developer\OpenFX folder or an openfx checkout.
#                                       Default: Resolve's, if installed; otherwise OpenFX ${LC_OFX_TAG} is downloaded.
#   -DLC_CUDA=AUTO|ON|OFF               the CUDA render path: AUTO builds it when the CUDA Toolkit is found,
#                                       ON fails without it, OFF leaves it out (Resolve then renders on the CPU)
#   -DLC_CUDA_ARCHITECTURES=...         GPU generations to compile for (default: see below)

cmake_minimum_required(VERSION 3.24)

if(NOT WIN32)
    message(FATAL_ERROR "CMakeLists.txt builds the Windows plugin. On macOS use the Makefile (make, make test).")
endif()

# One version for both platforms
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" GAAJU_VERSION LIMIT_COUNT 1)
project(Gaaju VERSION ${GAAJU_VERSION} LANGUAGES CXX)

# ---- OpenFX SDK ------------------------------------------------------------------------------
# Resolve's copy (Resolve 21 installs it under ProgramData, earlier versions next to the program)
# and the open-source release share the same Support library, laid out slightly differently.
set(LC_OFX_TAG "OFX_Release_1.5.1")
set(LC_OFX_SHA256 "8c5766e2e0896b79fab226a07c9effb52793f6bb14d0d30cf4631fddb5f87e84")
set(OFX_SDK "" CACHE PATH "OpenFX SDK folder. Empty: Resolve's if installed, otherwise download ${LC_OFX_TAG}")

set(_ofxRoot "${OFX_SDK}")
if(NOT _ofxRoot)
    string(REPLACE "\\" "/" _programData "$ENV{ProgramData}")
    foreach(_c "${_programData}/Blackmagic Design/DaVinci Resolve/Support/Developer/OpenFX"
               "C:/Program Files/Blackmagic Design/DaVinci Resolve/Developer/OpenFX")
        if(EXISTS "${_c}/Support/Library/ofxsCore.cpp")
            set(_ofxRoot "${_c}")
            break()
        endif()
    endforeach()
endif()
if(NOT _ofxRoot)
    include(FetchContent)
    cmake_policy(SET CMP0135 NEW)   # extracted files get the time of extraction
    FetchContent_Declare(openfx
        URL "https://github.com/AcademySoftwareFoundation/openfx/archive/refs/tags/${LC_OFX_TAG}.tar.gz"
        URL_HASH SHA256=${LC_OFX_SHA256}
        SOURCE_SUBDIR no-cmake)   # only the sources are needed, not openfx's own CMake project
    FetchContent_MakeAvailable(openfx)
    set(_ofxRoot "${openfx_SOURCE_DIR}")
endif()

if(EXISTS "${_ofxRoot}/OpenFX-1.4/include/ofxCore.h")
    set(OFX_INC "${_ofxRoot}/OpenFX-1.4/include")   # Resolve's layout
else()
    set(OFX_INC "${_ofxRoot}/include")              # openfx's layout
endif()
set(SUP "${_ofxRoot}/Support/Library")
if(NOT EXISTS "${OFX_INC}/ofxCore.h" OR NOT EXISTS "${SUP}/ofxsCore.cpp")
    message(FATAL_ERROR "No OpenFX SDK in \"${_ofxRoot}\": expected include/ofxCore.h (or OpenFX-1.4/include/ofxCore.h) "
                        "and Support/Library/ofxsCore.cpp. Pass -DOFX_SDK=<path>, or leave it empty to download ${LC_OFX_TAG}.")
endif()
message(STATUS "Gaaju ${PROJECT_VERSION}: OpenFX SDK ${_ofxRoot}")

# ---- CUDA ------------------------------------------------------------------------------------
set(LC_CUDA "AUTO" CACHE STRING "Build the CUDA render path: AUTO (if the CUDA Toolkit is found), ON (required), OFF")
set_property(CACHE LC_CUDA PROPERTY STRINGS AUTO ON OFF)
set(LC_CUDA_ARCHITECTURES "" CACHE STRING "GPU generations to compile for. Empty: Pascal (GTX 10) to Blackwell (RTX 50)")

string(TOUPPER "${LC_CUDA}" _cudaMode)
if(NOT _cudaMode STREQUAL "AUTO")
    if(LC_CUDA)
        set(_cudaMode ON)
    else()
        set(_cudaMode OFF)
    endif()
endif()

set(LC_HAVE_CUDA OFF)
if(NOT _cudaMode STREQUAL "OFF")
    include(CheckLanguage)
    check_language(CUDA)
    if(CMAKE_CUDA_COMPILER)
        enable_language(CUDA)
        set(LC_HAVE_CUDA ON)
    elseif(_cudaMode STREQUAL "ON")
        message(FATAL_ERROR "LC_CUDA=${LC_CUDA} but no CUDA Toolkit was found. Install the CUDA Toolkit 12.x and "
                            "build from a terminal opened after the install.")
    else()
        message(WARNING "CUDA Toolkit not found: building without the CUDA render path. Install the CUDA Toolkit "
                        "(with its Visual Studio integration) and delete the build folder to enable it.")
    endif()
endif()
message(STATUS "Gaaju: CUDA render path ${LC_HAVE_CUDA}")

if(LC_HAVE_CUDA AND NOT LC_CUDA_ARCHITECTURES)
    # Machine code for GTX 10 (Pascal), RTX 20 (Turing), RTX 30 (Ampere) and RTX 40 (Ada), plus PTX of the
    # newest generation the toolkit knows, which later GPUs compile when the plugin first loads.
    # CUDA 12.8 added RTX 50 (Blackwell); CUDA 13 dropped Pascal, so release builds use 12.9.
    set(LC_CUDA_ARCHITECTURES 61-real 75-real 86-real 89-real)
    if(CMAKE_CUDA_COMPILER_VERSION VERSION_GREATER_EQUAL 12.8)
        list(APPEND LC_CUDA_ARCHITECTURES 120-real 120-virtual)
    else()
        list(APPEND LC_CUDA_ARCHITECTURES 89-virtual)
    endif()
endif()

# ---- Targets ---------------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/src)

# Code shared by the plugin and the self-test
add_library(lc_core STATIC
    ${SRC}/Mixer.cpp
    ${SRC}/Platform.cpp
    ${SRC}/Profiles.cpp
    ${SRC}/LensBrowserModel.cpp)
if(LC_HAVE_CUDA)
    target_sources(lc_core PRIVATE ${SRC}/CudaKernel.cu)
    target_compile_definitions(lc_core PUBLIC LC_HAVE_CUDA=1)
    set_target_properties(lc_core PROPERTIES CUDA_ARCHITECTURES "${LC_CUDA_ARCHITECTURES}")
    # The static CUDA runtime: no CUDA DLL to ship; the NVIDIA driver is all a user needs
    find_package(CUDAToolkit REQUIRED)
    set_target_properties(lc_core PROPERTIES CUDA_RUNTIME_LIBRARY Static)
    target_link_libraries(lc_core PUBLIC CUDA::cudart_static)
    # cudart_static.lib asks for the static C runtime (LIBCMT); everything else uses the DLL runtime
    # (/MD, CMake's default), so ignore that request rather than link two runtimes (LNK4098).
    # The DLL runtime it is: the static one made the CPU fallback ~35% slower, and Resolve installs
    # the Visual C++ runtime anyway. Anything cudart truly needed from LIBCMT would fail to link.
    target_link_options(lc_core INTERFACE /NODEFAULTLIB:LIBCMT)
endif()
target_include_directories(lc_core PUBLIC ${SRC})
target_compile_definitions(lc_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES)
# Sources are UTF-8 (lens names, "…", "·"); without /utf-8 MSVC reads them in the ANSI code page
target_compile_options(lc_core PUBLIC
    $<$<COMPILE_LANGUAGE:CXX>:/utf-8 /W3 /wd4244 /wd4267 /wd4305>
    $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=/utf-8 -Xcompiler=/wd4244 -Wno-deprecated-gpu-targets>)
set_target_properties(lc_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

# The plugin: an OpenFX bundle around Gaaju.ofx (a DLL)
add_library(Gaaju MODULE
    ${SRC}/GaajuPlugin.cpp
    ${SRC}/LensBrowserWin.cpp
    ${SUP}/ofxsCore.cpp
    ${SUP}/ofxsImageEffect.cpp
    ${SUP}/ofxsInteract.cpp
    ${SUP}/ofxsLog.cpp
    ${SUP}/ofxsMultiThread.cpp
    ${SUP}/ofxsParams.cpp
    ${SUP}/ofxsProperty.cpp
    ${SUP}/ofxsPropertyValidation.cpp)
target_include_directories(Gaaju PRIVATE ${OFX_INC} ${_ofxRoot}/Support/include)
target_compile_definitions(Gaaju PRIVATE
    GAAJU_VERSION_MAJOR=${PROJECT_VERSION_MAJOR} GAAJU_VERSION_MINOR=${PROJECT_VERSION_MINOR})
target_link_libraries(Gaaju PRIVATE lc_core comctl32 user32 gdi32)
target_compile_options(Gaaju PRIVATE /wd4996)   # the SDK's own sprintf/strcpy use
set_target_properties(Gaaju PROPERTIES PREFIX "" SUFFIX ".ofx"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<1:bin>")

set(BUNDLE "${CMAKE_BINARY_DIR}/Gaaju.ofx.bundle")
file(GLOB PROFILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/profiles/*.json")
add_custom_command(TARGET Gaaju POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E remove_directory "${BUNDLE}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${BUNDLE}/Contents/Win64" "${BUNDLE}/Contents/Resources/profiles"
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:Gaaju>" "${BUNDLE}/Contents/Win64/Gaaju.ofx"
    COMMAND ${CMAKE_COMMAND} -E copy ${PROFILES} "${BUNDLE}/Contents/Resources/profiles/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/resources/ATTRIBUTION.txt" "${BUNDLE}/Contents/Resources/"
    COMMENT "Assembling Gaaju.ofx.bundle")

# Self-test: library, mixer, CPU kernel, and CPU vs CUDA
add_executable(selftest tests/selftest.cpp)
target_link_libraries(selftest PRIVATE lc_core)
set_target_properties(selftest PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<1:bin>")
add_dependencies(selftest Gaaju)   # it reads the profiles from the bundle

enable_testing()
add_test(NAME selftest COMMAND selftest "${CMAKE_BINARY_DIR}")
set_tests_properties(selftest PROPERTIES ENVIRONMENT "GAAJU_PROFILES=${BUNDLE}/Contents/Resources/profiles")

set(OFX_PLUGIN_DIR "C:/Program Files/Common Files/OFX/Plugins" CACHE PATH "Where `cmake --install` puts the plugin")
install(DIRECTORY "${BUNDLE}" DESTINATION "${OFX_PLUGIN_DIR}")

# ---- Downloads -------------------------------------------------------------------------------
set(DIST "${CMAKE_BINARY_DIR}/dist")
set(PACKAGE_NAME "Gaaju-${PROJECT_VERSION}-windows-x64")

# A zip holding the bundle folder, for installing by hand
set(ZIP "${DIST}/${PACKAGE_NAME}.zip")
add_custom_target(release_zip
    COMMAND ${CMAKE_COMMAND} -E make_directory "${DIST}"
    COMMAND ${CMAKE_COMMAND} -E rm -f "${ZIP}"
    COMMAND ${CMAKE_COMMAND} -E tar cf "${ZIP}" --format=zip Gaaju.ofx.bundle
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
    COMMENT "Packaging ${ZIP}")
add_dependencies(release_zip Gaaju)

# The installer, built with Inno Setup 6 (winget install JRSoftware.InnoSetup)
set(_pf86 "ProgramFiles(x86)")
find_program(ISCC_EXECUTABLE iscc
    PATHS "$ENV{${_pf86}}/Inno Setup 6" "$ENV{ProgramFiles}/Inno Setup 6" "$ENV{LOCALAPPDATA}/Programs/Inno Setup 6")
if(ISCC_EXECUTABLE)
    add_custom_target(installer
        COMMAND "${ISCC_EXECUTABLE}" /Q
                "/DAppVersion=${PROJECT_VERSION}"
                "/DBundleDir=${BUNDLE}"
                "/DSourceRoot=${CMAKE_CURRENT_SOURCE_DIR}/.."
                "/DOutputDir=${DIST}"
                "/DOutputName=${PACKAGE_NAME}"
                "${CMAKE_CURRENT_SOURCE_DIR}/installer/Gaaju.iss"
        COMMENT "Building ${DIST}/${PACKAGE_NAME}.exe"
        VERBATIM)
    add_dependencies(installer Gaaju)
else()
    add_custom_target(installer
        COMMAND ${CMAKE_COMMAND} -E echo "Inno Setup 6 not found: winget install JRSoftware.InnoSetup, then configure again."
        COMMAND ${CMAKE_COMMAND} -E false)
endif()
