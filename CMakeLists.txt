cmake_minimum_required(VERSION 3.16)
project(PiSzNo LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

enable_testing()
add_subdirectory(pb)
if(UNIX AND NOT APPLE AND NOT CMAKE_CROSSCOMPILING) 
    add_subdirectory(network) 
endif()