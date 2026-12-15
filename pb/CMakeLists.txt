set(PB_WARNING_FLAGS
    -Wall
    -Wextra
    -Wpedantic
    -Wconversion
    -Wshadow
    -Wnon-virtual-dtor
    -Woverloaded-virtual
)

add_library(pb STATIC src/i2c.cpp src/one_wire.cpp src/weather_station.cpp src/avr_bus.cpp)
target_include_directories(pb PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(pb PRIVATE ${PB_WARNING_FLAGS})

# Example program: shows how to use the library (the course requires a main.cpp).
add_executable(pb_example examples/main.cpp)
target_link_libraries(pb_example PRIVATE pb)
target_compile_options(pb_example PRIVATE ${PB_WARNING_FLAGS})

# Unit tests (CTest)
set(PB_TESTS
    measurement
    ring_buffer
    buses
    sensor
    i2c
    one_wire
    weather_station
)

foreach(TEST_NAME IN LISTS PB_TESTS)
    set(TARGET_NAME "pb_test_${TEST_NAME}")
    add_executable(${TARGET_NAME} "tests/test_${TEST_NAME}.cpp")
    target_include_directories(${TARGET_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(${TARGET_NAME} PRIVATE pb)
    target_compile_options(${TARGET_NAME} PRIVATE ${PB_WARNING_FLAGS})
    add_test(NAME ${TARGET_NAME} COMMAND ${TARGET_NAME})
endforeach()