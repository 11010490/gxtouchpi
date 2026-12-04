cmake_minimum_required(VERSION 3.16)
project(gxtouch-bridge LANGUAGES CXX VERSION 1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

option(GXTOUCH_BUILD_TESTS "Build the unit tests" ON)

find_package(Qt6 REQUIRED COMPONENTS Core Network)

add_library(gxtouchbridge STATIC
    src/config.cpp
    src/discovery.cpp
    src/displaysettings.cpp
    src/mqtt.cpp
    src/pairing.cpp
    src/session.cpp
    src/statusfile.cpp
    src/upstream.cpp
)
target_include_directories(gxtouchbridge PUBLIC src)
target_link_libraries(gxtouchbridge PUBLIC Qt6::Core Qt6::Network)
target_compile_definitions(gxtouchbridge PUBLIC QT_NO_KEYWORDS)

add_executable(gxtouch-bridge src/main.cpp)
target_link_libraries(gxtouch-bridge PRIVATE gxtouchbridge)
install(TARGETS gxtouch-bridge RUNTIME DESTINATION bin)

if(GXTOUCH_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    foreach(name mqtt displaysettings session upstream pairing)
        add_executable(tst_${name} tests/tst_${name}.cpp)
        target_link_libraries(tst_${name} PRIVATE gxtouchbridge Qt6::Test)
        add_test(NAME ${name} COMMAND tst_${name})
    endforeach()
endif()
