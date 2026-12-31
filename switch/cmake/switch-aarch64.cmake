# Nintendo Switch (homebrew, devkitA64) cross build, driven from a Windows host.
#
# devkitPro's own cmake/Switch.cmake refuses to run when CMake's host is Windows
# ("CMake must be installed and launched from msys2"), because those scripts were
# written for a POSIX host. This file reuses devkitPro's platform pieces without
# that check:
#   * cmake/dkp-toolchain-common.cmake   (the toolchain macro)
#   * cmake/Platform/NintendoSwitch.cmake (arch flags, libnx link line, nx_* helpers)
# so the build stays the official one apart from the host.

cmake_policy(SET CMP0219 NEW)

if(NOT DEFINED ENV{DEVKITPRO})
  message(FATAL_ERROR "Please set the DEVKITPRO environment variable before configuring.")
endif()
file(TO_CMAKE_PATH "$ENV{DEVKITPRO}" DEVKITPRO)

list(APPEND CMAKE_MODULE_PATH "${DEVKITPRO}/cmake")

set(CMAKE_SYSTEM_NAME NintendoSwitch)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

# devkitPro's macro sets this relative to its own cmake directory; from our file
# the path has to be given explicitly.
if(NOT CMAKE_USER_MAKE_RULES_OVERRIDE)
  set(CMAKE_USER_MAKE_RULES_OVERRIDE "${DEVKITPRO}/cmake/dkp-rule-overrides.cmake")
endif()
include("${DEVKITPRO}/cmake/dkp-toolchain-common.cmake")
__dkp_toolchain(devkitA64 aarch64 aarch64-none-elf)

set(NX_ROOT ${DEVKITPRO}/libnx)
set(DKP_INSTALL_PREFIX_INIT ${DEVKITPRO}/portlibs/switch)
__dkp_platform_prefix(${DEVKITPRO}/portlibs/switch ${NX_ROOT})

# devkitPro's own cmake/Switch.cmake refuses to run when CMake's host is Windows, so this
# file reuses its pieces by hand. The platform file is the important one: it sets
# NINTENDO_SWITCH (the game's CMakeLists makes the NRO with it), the cortex-a57 flags,
# -D__SWITCH__, the libnx link line, and the nx_generate_nacp / nx_create_nro helpers.
include("${DEVKITPRO}/cmake/Platform/NintendoSwitch.cmake")

# __dkp_init_platform_settings() puts the architecture and platform flags in
# CMAKE_<LANG>_FLAGS_INIT, which CMake ignores once CMAKE_<LANG>_FLAGS is set on the
# command line. They are set here as cache entries instead, so the flags do not depend on
# what the caller passes, and the compatibility header and the stub headers are on every
# compile line.
set(GT4R_SWITCH_STUBS "${CMAKE_CURRENT_LIST_DIR}/stubs")
set(GT4R_SWITCH_COMPAT "${CMAKE_CURRENT_LIST_DIR}/switch_compat.h")
set(_gt4r_switch_flags
    "${NX_ARCH_SETTINGS} ${NX_COMMON_FLAGS} -mearly-ra=none -mno-outline-atomics -I${GT4R_SWITCH_STUBS} -include ${GT4R_SWITCH_COMPAT}")
set(CMAKE_C_FLAGS "${_gt4r_switch_flags}" CACHE STRING "C flags for the Switch build" FORCE)
set(CMAKE_CXX_FLAGS "${_gt4r_switch_flags}" CACHE STRING "C++ flags for the Switch build" FORCE)
set(CMAKE_C_FLAGS_RELEASE "-O3 -DNDEBUG -fno-math-errno -fno-trapping-math" CACHE STRING "C Release flags for Switch" FORCE)
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG -fno-math-errno -fno-trapping-math" CACHE STRING "C++ Release flags for Switch" FORCE)
set(CMAKE_EXE_LINKER_FLAGS "${NX_LINKER_FLAGS} -mearly-ra=none -mno-outline-atomics" CACHE STRING "Linker flags for the Switch build" FORCE)

# The engine's own prebuilt SDL3 (installed next to the toolchain) has to be found.
if(DEFINED ENV{GT4R_SDL3_PREFIX})
  file(TO_CMAKE_PATH "$ENV{GT4R_SDL3_PREFIX}" _sdl3_prefix)
  __dkp_platform_prefix(${_sdl3_prefix})
endif()

find_program(PKG_CONFIG_EXECUTABLE NAMES aarch64-none-elf-pkg-config HINTS "${DEVKITPRO}/portlibs/switch/bin")
if (NOT PKG_CONFIG_EXECUTABLE)
  message(FATAL_ERROR "Could not find aarch64-none-elf-pkg-config: try installing switch-pkg-config")
endif()
find_program(NX_ELF2NRO_EXE NAMES elf2nro HINTS "${DEVKITPRO}/tools/bin")
find_program(NX_NACPTOOL_EXE NAMES nacptool HINTS "${DEVKITPRO}/tools/bin")
find_program(NX_ELF2NSO_EXE NAMES elf2nso HINTS "${DEVKITPRO}/tools/bin")
find_program(NX_BUILD_PFS0_EXE NAMES build_pfs0 HINTS "${DEVKITPRO}/tools/bin")
find_program(NX_NPDMTOOL_EXE NAMES npdmtool HINTS "${DEVKITPRO}/tools/bin")
find_program(NX_UAM_EXE NAMES uam HINTS "${DEVKITPRO}/tools/bin")
find_file(NX_DEFAULT_ICON NAMES default_icon.jpg HINTS "${NX_ROOT}" NO_CMAKE_FIND_ROOT_PATH)

# pkg-config for the portlibs (EGL, GLESv2, zlib, libcurl) has to look in the portlibs tree.
set(ENV{PKG_CONFIG_PATH} "${DEVKITPRO}/portlibs/switch/lib/pkgconfig")
set(ENV{PKG_CONFIG_LIBDIR} "${DEVKITPRO}/portlibs/switch/lib/pkgconfig")

# Switch libcurl (devkitPro switch-curl, backed by Horizon OS native ssl service + zlib).
if(EXISTS "${DEVKITPRO}/portlibs/switch/lib/libcurl.a")
  set(CURL_INCLUDE_DIR "${DEVKITPRO}/portlibs/switch/include" CACHE PATH "Switch libcurl include dir" FORCE)
  set(CURL_LIBRARY "${DEVKITPRO}/portlibs/switch/lib/libcurl.a" CACHE FILEPATH "Switch libcurl static library" FORCE)
endif()
