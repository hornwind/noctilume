cmake_minimum_required(VERSION 3.24)
project(Noctilume LANGUAGES CXX)
if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Use the x64 MSVC developer environment")
endif()

find_program(FXC fxc HINTS "$ENV{WindowsSdkDir}/bin/$ENV{WindowsSDKVersion}/x64" REQUIRED)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_library(ambient_runtime STATIC src/runtime/application.cpp src/runtime/graphics.cpp)
target_include_directories(ambient_runtime PUBLIC src)
target_compile_features(ambient_runtime PUBLIC cxx_std_20)
target_compile_definitions(ambient_runtime PUBLIC UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
target_compile_options(ambient_runtime PUBLIC /W4 /permissive- /utf-8 "$<$<CONFIG:Release>:/O2;/GL;/arch:AVX2>")
target_link_options(ambient_runtime INTERFACE "$<$<CONFIG:Release>:/LTCG;/OPT:REF;/OPT:ICF>")
target_link_libraries(ambient_runtime PUBLIC d3d11 dxgi dxcore wtsapi32 uuid shell32)

function(add_ambient_app target)
    add_executable(${target} WIN32 ${ARGN})
    target_link_libraries(${target} PRIVATE ambient_runtime)
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/${target}/shaders")
endfunction()

# Each entry point named <stage>Main produces <file>_<stage>.h in this app's directory.
function(embed_shaders target source profile)
    get_filename_component(stem "${source}" NAME_WE)
    set(directory "${CMAKE_CURRENT_BINARY_DIR}/${target}/shaders")
    foreach(stage IN LISTS ARGN)
        set(symbol "${stem}_${stage}")
        set(header "${directory}/${symbol}.h")
        add_custom_command(OUTPUT "${header}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${directory}"
            COMMAND "${FXC}" /nologo /O3 /T ${profile} /E ${stage}Main
                    /Fh "${header}" /Vn ${symbol} "${CMAKE_CURRENT_SOURCE_DIR}/${source}"
            DEPENDS "${source}" VERBATIM)
        target_sources(${target} PRIVATE "${header}")
    endforeach()
endfunction()

add_ambient_app(Noctilume src/main.cpp src/renderer/renderer.cpp
    src/simulation/scene.cpp src/simulation/initial.cpp src/simulation/arrivals.cpp
    src/simulation/encounters.cpp src/simulation/sky.cpp src/simulation/fireworks.cpp)
embed_shaders(Noctilume shaders/glow.hlsl vs_5_0 vs particle nucleus lens)
embed_shaders(Noctilume shaders/glow.hlsl ps_5_0 ps aurora nebula nucleusps lensps)

add_ambient_app(Waves src/waves/main.cpp src/waves/renderer.cpp src/waves/plants.cpp src/waves/wisps.cpp)
embed_shaders(Waves shaders/waves.hlsl vs_5_0 sky surface plant)
embed_shaders(Waves shaders/waves.hlsl ps_5_0 atmosphere shade foliage)
embed_shaders(Waves shaders/waves.hlsl cs_5_0 surf)
