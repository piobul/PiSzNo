cmake_minimum_required(VERSION 3.16)
project(piszno_network LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

# Wspólny moduł protokołu TLV (używany przez serwer i klienta)
add_library(piszno_net_common STATIC
    common/tlv.cpp
)
target_include_directories(piszno_net_common PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/common
)
target_compile_options(piszno_net_common PRIVATE
    -Wall -Wextra -Wpedantic
)

# Moduły serwera (teraz shared_state.cpp; w kroku 3 dojdzie server/uart_reader.cpp)
set(NET_SERVER_LIB_SOURCES
    server/shared_state.cpp
    server/uart_reader.cpp
)
if(NET_SERVER_LIB_SOURCES)
    add_library(piszno_net_server STATIC ${NET_SERVER_LIB_SOURCES})
    target_include_directories(piszno_net_server PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/server
    )
    target_link_libraries(piszno_net_server PUBLIC
        piszno_net_common
        Threads::Threads
    )
    target_compile_options(piszno_net_server PRIVATE
        -Wall -Wextra -Wpedantic
    )
endif()

# Testy jednostkowe CTest
enable_testing()

set(NET_TESTS
    tlv
    shared_state
    uart_reader
)

foreach(test_name IN LISTS NET_TESTS)
    add_executable(net_test_${test_name} tests/test_${test_name}.cpp)
    target_link_libraries(net_test_${test_name} PRIVATE
        piszno_net_common
        Threads::Threads
    )
    if(TARGET piszno_net_server)
        target_link_libraries(net_test_${test_name} PRIVATE piszno_net_server)
    endif()
    target_compile_options(net_test_${test_name} PRIVATE
        -Wall -Wextra -Wpedantic
    )
    add_test(NAME net_test_${test_name} COMMAND net_test_${test_name})
endforeach()

# Pliki wykonywalne serwera i klienta konsolowego
add_executable(piszno_server server/main.cpp)
target_link_libraries(piszno_server PRIVATE
    piszno_net_server
)
target_compile_options(piszno_server PRIVATE
    -Wall -Wextra -Wpedantic
)

add_executable(piszno_client client/main.cpp)
target_link_libraries(piszno_client PRIVATE
    piszno_net_common
    Threads::Threads
)
target_compile_options(piszno_client PRIVATE
    -Wall -Wextra -Wpedantic
)