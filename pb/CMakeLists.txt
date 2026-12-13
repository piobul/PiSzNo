# The library has only headers for now, so it is an INTERFACE library:
# nothing is compiled, but everyone who links it gets the include path.
# When the first .cpp file appears, change it to a normal library (see the comment below).
add_library(pb INTERFACE)
target_include_directories(pb INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)

# Example program: shows how to use the library (the course requires a main.cpp).
add_executable(pb_example examples/main.cpp)
target_link_libraries(pb_example PRIVATE pb)
target_compile_options(pb_example PRIVATE -Wall -Wextra -Wpedantic)

# Unit tests (CTest)
set(PB_TESTS
    measurement
    ring_buffer
    buses
    sensors
)

foreach(TEST_NAME IN LISTS PB_TESTS)
    set(TARGET_NAME "pb_test_${TEST_NAME}")
    add_executable(${TARGET_NAME} "tests/test_${TEST_NAME}.cpp")
    target_include_directories(${TARGET_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(${TARGET_NAME} PRIVATE pb)
    target_compile_options(${TARGET_NAME} PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wshadow
        -Wnon-virtual-dtor
        -Woverloaded-virtual
    )
    add_test(NAME ${TARGET_NAME} COMMAND ${TARGET_NAME})
endforeach()


# Later, when src/*.cpp exist:
#   add_library(pb STATIC src/i2c.cpp src/one_wire.cpp src/weather_station.cpp)
#   target_include_directories(pb PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)