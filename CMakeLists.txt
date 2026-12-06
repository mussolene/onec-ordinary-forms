cmake_minimum_required(VERSION 3.20)

project(onec-ordinary-forms LANGUAGES CXX)

set(OOF_VERSION "1.0.0-rc.5")
option(OOF_PORTABLE "Build the CLI against static third-party libraries" OFF)

if(OOF_PORTABLE AND MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

include(CTest)

add_subdirectory(sidecars/onec-form-native)
