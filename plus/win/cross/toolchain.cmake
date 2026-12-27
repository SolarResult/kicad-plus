# Cross toolchain: host clang/lld + MSYS2 clang64 packages mounted at /clang64.
set( CMAKE_SYSTEM_NAME Windows )
set( CMAKE_SYSTEM_PROCESSOR AMD64 )
set( MINGW ON )

set( _triple x86_64-w64-mingw32 )
set( CMAKE_C_COMPILER clang )
set( CMAKE_CXX_COMPILER clang++ )
set( CMAKE_C_COMPILER_TARGET ${_triple} )
set( CMAKE_CXX_COMPILER_TARGET ${_triple} )
set( CMAKE_AR llvm-ar )
set( CMAKE_RANLIB llvm-ranlib )
set( CMAKE_RC_COMPILER /win/cross/bin/windres )

set( CMAKE_SYSROOT /clang64 )
# clang itself uses its own builtin headers; the runtime (compiler-rt) comes from MSYS2.
set( _link "-resource-dir /clang64/lib/clang/23 -fuse-ld=lld -rtlib=compiler-rt -unwindlib=libunwind -L/clang64/lib" )
# Keep the paths of the build computer out of the binaries
set( _map "-ffile-prefix-map=${CMAKE_SOURCE_DIR}/= -ffile-prefix-map=${CMAKE_BINARY_DIR}/=" )
set( CMAKE_C_FLAGS_INIT "-w ${_map}" )
set( CMAKE_CXX_FLAGS_INIT "-stdlib=libc++ -w ${_map}" )
set( CMAKE_EXE_LINKER_FLAGS_INIT "${_link}" )
set( CMAKE_SHARED_LINKER_FLAGS_INIT "${_link}" )
set( CMAKE_MODULE_LINKER_FLAGS_INIT "${_link}" )

set( CMAKE_FIND_ROOT_PATH /clang64 )
set( CMAKE_SYSTEM_PREFIX_PATH / )
set( CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER )
set( CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY )
set( CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY )
set( CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY )
