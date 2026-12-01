cmake_minimum_required(VERSION 3.16)
# Must be set before project(): ESP-IDF reads the app descriptor version here.
set(PROJECT_VER "0.1.0-aoitori")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

project(FoloToy-AI-Passport)
