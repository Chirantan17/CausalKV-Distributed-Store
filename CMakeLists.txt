cmake_minimum_required(VERSION 3.16)
project(distributed_tx_kv LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_compile_options(-Wall -Wextra -O2 -pthread)
include_directories(${PROJECT_SOURCE_DIR}/include)

add_executable(kv_node src/main.cpp)
target_link_libraries(kv_node PRIVATE pthread)

add_executable(kv_client src/client.cpp)
target_link_libraries(kv_client PRIVATE pthread)
