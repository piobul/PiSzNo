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
add_executable(pb_test_ring_buffer tests/test_ring_buffer.cpp)
target_link_libraries(pb_test_ring_buffer PRIVATE pb)
target_compile_options(pb_test_ring_buffer PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME RingBufferTest COMMAND pb_test_ring_buffer)

add_executable(pb_test_buses tests/test_buses.cpp)
target_include_directories(pb_test_buses PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(pb_test_buses PRIVATE pb)
target_compile_options(pb_test_buses PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME BusesTest COMMAND pb_test_buses)

add_executable(pb_test_sensors tests/test_sensors.cpp)
target_include_directories(pb_test_sensors PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(pb_test_sensors PRIVATE pb)
target_compile_options(pb_test_sensors PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME SensorsTest COMMAND pb_test_sensors)

# Later, when src/*.cpp exist:
#   add_library(pb STATIC src/i2c.cpp src/one_wire.cpp src/weather_station.cpp)
#   target_include_directories(pb PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)