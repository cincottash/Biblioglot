# The phone's offline sentence translator: Mozilla's Bergamot (MPL-2.0) as one library with a C interface. Built on its
# own with the Android NDK, before the app (Bergamot takes a while and never changes):
#
#   cmake -S src/translator -B <build> -G Ninja -DBERGAMOT_SOURCE_DIR=<bergamot-translator with its submodules>
#         -DCMAKE_TOOLCHAIN_FILE=<ndk>/build/cmake/android.toolchain.cmake -DANDROID_ABI=arm64-v8a
#         -DANDROID_PLATFORM=android-28 -DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Release
#
# The app is then configured with -DFREEREADER_ANDROID_TRANSLATOR_DIR=<folder holding <abi>/libbiblioglot_translator.so>.
#
# For an iPad or iPhone, on a Mac: -DCMAKE_TOOLCHAIN_FILE=src/translator/ios.cmake (its full path) instead of Android's
# settings; the framework it makes goes into the app's Frameworks folder (.github/workflows/ipad.yml).
cmake_minimum_required(VERSION 3.21)
project(biblioglot_translator CXX C)

set(BERGAMOT_SOURCE_DIR "" CACHE PATH "bergamot-translator's source, with its submodules")
if(NOT EXISTS "${BERGAMOT_SOURCE_DIR}/src/translator/service.h")
    message(FATAL_ERROR "BERGAMOT_SOURCE_DIR isn't bergamot-translator's source: ${BERGAMOT_SOURCE_DIR}")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)   # the options set here count in Bergamot's own files

# Android has its threads in the C library; the check for them can't run a program while cross-compiling.
set(CMAKE_HAVE_THREADS_LIBRARY 1)
set(CMAKE_USE_PTHREADS_INIT 1)
set(CMAKE_USE_WIN32_THREADS_INIT 0)
set(THREADS_PREFER_PTHREAD_FLAG ON)

if(ANDROID AND CMAKE_ANDROID_ARCH_ABI STREQUAL "arm64-v8a" OR IOS)
    set(ARM64 ON)
endif()

# No Intel MKL, no programs of its own, its own PCRE2. An ARM phone multiplies its matrices with Ruy, which Bergamot
# chooses itself; the other processors (the emulator) take the "minimal" variant, as the desktop's program.
if(ARM64)
    set(USE_WASM_COMPATIBLE_SOURCE OFF CACHE BOOL "" FORCE)
else()
    set(USE_WASM_COMPATIBLE_SOURCE ON CACHE BOOL "" FORCE)
endif()
set(COMPILE_LIBRARY_ONLY ON CACHE BOOL "" FORCE)
set(USE_MKL OFF CACHE BOOL "" FORCE)
set(COMPILE_CUDA OFF CACHE BOOL "" FORCE)
set(COMPILE_TESTS OFF CACHE BOOL "" FORCE)
set(GIT_SUBMODULE OFF CACHE BOOL "" FORCE)
set(SSPLIT_USE_INTERNAL_PCRE2 ON CACHE BOOL "" FORCE)
if(IOS)   # as on Android: Ruy for all of it, not Apple's Accelerate
    set(USE_APPLE_ACCELERATE OFF CACHE BOOL "" FORCE)
    set(USE_RUY_SGEMM ON CACHE BOOL "" FORCE)
endif()
if(ARM64)
    set(BUILD_ARCH "armv8-a" CACHE STRING "" FORCE)
elseif(CMAKE_ANDROID_ARCH_ABI STREQUAL "x86_64")
    set(BUILD_ARCH "x86-64-v2" CACHE STRING "" FORCE)
endif()

add_subdirectory(${BERGAMOT_SOURCE_DIR} bergamot EXCLUDE_FROM_ALL)

add_library(biblioglot_translator SHARED biblioglot_translator.cpp)
target_link_libraries(biblioglot_translator PRIVATE bergamot-translator)
# Only the four functions are seen from outside; what isn't used is left out. Google Play requires libraries that work
# with 16 KB memory pages.
target_compile_options(biblioglot_translator PRIVATE -fvisibility=hidden)
if(IOS)
    target_link_options(biblioglot_translator PRIVATE "-Wl,-exported_symbol,_biblioglot_translator_*" -Wl,-dead_strip -Wl,-x)
    set_target_properties(biblioglot_translator PROPERTIES FRAMEWORK TRUE MACOSX_FRAMEWORK_IDENTIFIER org.cincottash.biblioglot.translator
        MACOSX_FRAMEWORK_BUNDLE_VERSION 1 MACOSX_FRAMEWORK_SHORT_VERSION_STRING 1.0)
else()
    target_link_options(biblioglot_translator PRIVATE -Wl,--exclude-libs,ALL -Wl,--gc-sections -Wl,-z,max-page-size=16384 -s)
endif()
