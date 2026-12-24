cmake_minimum_required(VERSION 3.20)
project(effect-rpc-example LANGUAGES CXX)

add_subdirectory(../.. reflectcpp EXCLUDE_FROM_ALL)
add_executable(server server.cpp)
target_link_libraries(server PRIVATE reflectcpp::reflectcpp)
