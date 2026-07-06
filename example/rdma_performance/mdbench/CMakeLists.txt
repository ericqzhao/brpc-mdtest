cmake_minimum_required(VERSION 3.16)
project(mdbench CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(mdbench_core
  src/barrier.cpp
  src/engine.cpp
  src/phase.cpp
  src/stats.cpp
  src/workload.cpp
  src/worker.cpp
  src/backends/memory_backend.cpp
  src/backends/posix_backend.cpp
)

target_include_directories(mdbench_core PUBLIC include)
target_compile_options(mdbench_core PRIVATE -Wall -Wextra -Wpedantic)

add_executable(mdbench src/main.cpp)
target_link_libraries(mdbench PRIVATE mdbench_core pthread)
