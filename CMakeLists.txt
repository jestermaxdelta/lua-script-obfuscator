cmake_minimum_required(VERSION 3.24)
project(LuaScriptObfuscator VERSION 2.2.1 LANGUAGES C CXX)
include(FetchContent)
set(LUAU_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_CLI ON CACHE BOOL "" FORCE)
set(LUAU_STATIC_CRT ON CACHE BOOL "" FORCE)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# Luau 0.751
FetchContent_Declare(luau
  URL https://codeload.github.com/luau-lang/luau/tar.gz/658989e5a686c2983fc47bbf28c20a4733aef232
  URL_HASH SHA256=0a57088d6fae0e1cad01fc7de6f8dfc0dafbeece10253c240549afeedfbea1f1
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(luau)
add_executable(veil src/main.cpp src/transform.cpp src/max.cpp src/locals.cpp src/constants.cpp src/release.cpp)
set_target_properties(veil PROPERTIES OUTPUT_NAME "obfuscator")
target_compile_features(veil PRIVATE cxx_std_20)
target_link_libraries(veil PRIVATE Luau.Compiler Luau.Ast Luau.Bytecode)
if(MSVC)
  target_compile_options(veil PRIVATE /W4 /utf-8 /permissive- /EHsc)
  target_link_options(veil PRIVATE /STACK:16777216)
endif()
