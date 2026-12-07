cmake_minimum_required(VERSION 3.20)

project(EIGHTY_SERVER CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(spdlog CONFIG REQUIRED)

set(SERVER_SOURCES src/main.cpp)

# Windows executable icon
if(WIN32)
    list(APPEND SERVER_SOURCES server.rc)
endif()

add_executable(EIGHTY_SERVER ${SERVER_SOURCES})

target_link_libraries(EIGHTY_SERVER PRIVATE EIGHTY_CORE)

set_target_properties(EIGHTY_SERVER PROPERTIES
    OUTPUT_NAME "eighty-server")
