cmake_minimum_required(VERSION 3.16)
# Set before project(): ESP-IDF reads PROJECT_VER while including project.cmake.
if(NOT DEFINED PROJECT_VER)
  set(PROJECT_VER "0.1.0-relief-r9-full-t5g")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

project(FoloToy-AI-Passport)
