cmake_minimum_required(VERSION 3.22.1)

project(gpu_particles LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# System.loadLibrary("native-lib")  ->  libnative-lib.so
add_library(native-lib SHARED native-lib.cpp)

target_include_directories(native-lib PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Maksimal CPU unumdorligi: NEON avto-vektorizatsiya uchun -O3 + fast-math.
# JNIEXPORT visibility("default") bo'lgani uchun -fvisibility=hidden JNI ni yashirmaydi.
target_compile_options(native-lib PRIVATE
        -O3
        -ffast-math
        -funroll-loops
        -fvisibility=hidden
        -Wall
        -Wno-unused-parameter)

# 16 KB page size (Android 15+ talabi) va build-id.
target_link_options(native-lib PRIVATE
        "-Wl,-z,max-page-size=16384"
        "-Wl,--build-id=sha1")

find_library(log-lib log)
find_library(glesv3-lib GLESv3)

target_link_libraries(native-lib PRIVATE
        ${log-lib}
        ${glesv3-lib})
