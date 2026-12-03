cmake_minimum_required(VERSION 3.16)
project(EmuPS1game VERSION 0.7.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SDL2 REQUIRED)

add_library(imgui STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_sdl2.cpp
    third_party/imgui/backends/imgui_impl_sdlrenderer2.cpp
)
target_include_directories(imgui PUBLIC
    third_party/imgui
    ${SDL2_INCLUDE_DIRS}
)
target_link_libraries(imgui PUBLIC ${SDL2_LIBRARIES})

add_executable(EmuPS1game
    src/main.cpp
    src/app.cpp
    src/settings.cpp
    src/i18n.cpp
    src/loader.cpp
    src/icon.cpp
    src/emulator.cpp
    src/cpu.cpp
    src/gte.cpp
    src/mdec.cpp
    src/spu.cpp
    src/controllers.cpp
    src/memory.cpp
    src/gpu.cpp
    src/hardware.cpp
    src/disc.cpp
    src/cdrom.cpp
    src/log.cpp
)

target_include_directories(EmuPS1game PRIVATE src)
target_link_libraries(EmuPS1game PRIVATE imgui)

enable_testing()
add_executable(cpu_test tests/cpu_test.cpp src/cpu.cpp src/gte.cpp src/mdec.cpp src/spu.cpp
    src/controllers.cpp src/memory.cpp
    src/emulator.cpp src/gpu.cpp src/hardware.cpp src/disc.cpp src/cdrom.cpp src/log.cpp)
target_include_directories(cpu_test PRIVATE src)
add_test(NAME cpu_test COMMAND cpu_test)
add_executable(gpu_test tests/gpu_test.cpp src/gpu.cpp src/mdec.cpp src/spu.cpp
    src/controllers.cpp src/hardware.cpp src/memory.cpp
    src/disc.cpp src/cdrom.cpp src/log.cpp)
target_include_directories(gpu_test PRIVATE src)
add_test(NAME gpu_test COMMAND gpu_test)
add_executable(disc_test tests/disc_test.cpp src/disc.cpp src/cdrom.cpp src/mdec.cpp src/spu.cpp
    src/controllers.cpp src/hardware.cpp
    src/memory.cpp src/gpu.cpp src/log.cpp)
target_include_directories(disc_test PRIVATE src)
add_test(NAME disc_test COMMAND disc_test)
add_executable(gte_test tests/gte_test.cpp src/gte.cpp src/log.cpp)
target_include_directories(gte_test PRIVATE src)
add_test(NAME gte_test COMMAND gte_test)
add_executable(mdec_test tests/mdec_test.cpp src/mdec.cpp src/log.cpp)
target_include_directories(mdec_test PRIVATE src)
add_test(NAME mdec_test COMMAND mdec_test)
add_executable(spu_test tests/spu_test.cpp src/spu.cpp src/log.cpp)
target_include_directories(spu_test PRIVATE src)
add_test(NAME spu_test COMMAND spu_test)
add_executable(pad_test tests/pad_test.cpp src/controllers.cpp src/log.cpp)
target_include_directories(pad_test PRIVATE src)
add_test(NAME pad_test COMMAND pad_test)

if(WIN32)
    target_link_libraries(EmuPS1game PRIVATE comdlg32)
    target_sources(EmuPS1game PRIVATE src/app.rc)
endif()

if(MSVC)
    target_compile_options(EmuPS1game PRIVATE /W4 /utf-8)
    target_compile_options(imgui PRIVATE /W0)
else()
    target_compile_options(EmuPS1game PRIVATE -Wall -Wextra)
    target_compile_options(imgui PRIVATE -w)
endif()

install(TARGETS EmuPS1game RUNTIME DESTINATION bin)
