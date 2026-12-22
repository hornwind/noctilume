cmake_minimum_required(VERSION 3.24)
project(Noctilume LANGUAGES CXX)
if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Use the x64 MSVC developer environment")
endif()

find_program(FXC fxc HINTS "$ENV{WindowsSdkDir}/bin/$ENV{WindowsSDKVersion}/x64" REQUIRED)
add_executable(Noctilume WIN32 src/main.cpp src/renderer/renderer.cpp
    src/simulation/scene.cpp src/simulation/initial.cpp src/simulation/arrivals.cpp
    src/simulation/encounters.cpp src/simulation/sky.cpp src/simulation/fireworks.cpp)
foreach(stage IN ITEMS vs particle ps aurora nebula nucleus nucleusps lens lensps)
    set(profile vs_5_0)
    if(stage STREQUAL "ps" OR stage STREQUAL "aurora" OR stage STREQUAL "nebula" OR stage STREQUAL "nucleusps" OR stage STREQUAL "lensps")
        set(profile ps_5_0)
    endif()
    set(header "${CMAKE_CURRENT_BINARY_DIR}/glow_${stage}.h")
    add_custom_command(OUTPUT "${header}"
        COMMAND "${FXC}" /nologo /O3 /T ${profile} /E ${stage}Main
                /Fh "${header}" /Vn glow_${stage} "${CMAKE_CURRENT_SOURCE_DIR}/shaders/glow.hlsl"
        DEPENDS shaders/glow.hlsl VERBATIM)
    target_sources(Noctilume PRIVATE "${header}")
endforeach()
target_include_directories(Noctilume PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_features(Noctilume PRIVATE cxx_std_20)
target_compile_definitions(Noctilume PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
set_property(TARGET Noctilume PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_compile_options(Noctilume PRIVATE /W4 /permissive- /utf-8 "$<$<CONFIG:Release>:/O2;/GL;/arch:AVX2>")
target_link_options(Noctilume PRIVATE "$<$<CONFIG:Release>:/LTCG;/OPT:REF;/OPT:ICF>")
target_link_libraries(Noctilume PRIVATE d3d11 dxgi dxcore wtsapi32 uuid shell32)
