cmake_minimum_required(VERSION 3.16)
project(EmuPS1game VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SDL2 REQUIRED)

add_executable(EmuPS1game
    src/main.cpp
)

target_include_directories(EmuPS1game PRIVATE
    src
    ${SDL2_INCLUDE_DIRS}
)

target_link_libraries(EmuPS1game PRIVATE ${SDL2_LIBRARIES})

if(MSVC)
    target_compile_options(EmuPS1game PRIVATE /W4)
else()
    target_compile_options(EmuPS1game PRIVATE -Wall -Wextra)
endif()

install(TARGETS EmuPS1game RUNTIME DESTINATION bin)
