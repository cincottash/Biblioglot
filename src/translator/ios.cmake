# For an iPad or iPhone: the translator, and the libraries it builds on the way (PCRE2 is told nothing but this file).
set(CMAKE_SYSTEM_NAME iOS)
set(CMAKE_SYSTEM_PROCESSOR arm64)
set(CMAKE_OSX_ARCHITECTURES arm64)   # an Intel Mac would build for its own processor
set(CMAKE_OSX_SYSROOT iphoneos)
set(CMAKE_OSX_DEPLOYMENT_TARGET 17.0)
set(CMAKE_MACOSX_BUNDLE OFF)   # their own small programs aren't apps
