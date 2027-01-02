#
# RMG-Input-Mixed CMakeLists.txt
#

# Qt isn't used here, so nothing else raises the
# standard above the default of the compiler
set(CMAKE_CXX_STANDARD 20)

# disable lib prefix
set(CMAKE_SHARED_LIBRARY_PREFIX "")

add_library(RMG-Input-Mixed SHARED main.cpp)

target_include_directories(RMG-Input-Mixed PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../
)

target_link_libraries(RMG-Input-Mixed RMG-Core)
