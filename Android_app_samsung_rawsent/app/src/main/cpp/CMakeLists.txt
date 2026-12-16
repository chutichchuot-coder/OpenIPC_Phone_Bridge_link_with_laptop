cmake_minimum_required(VERSION 3.22.1)
project(bridge-native)

add_library(bridge-native SHARED native-lib.cpp)
target_compile_features(bridge-native PRIVATE cxx_std_20)
target_compile_options(bridge-native PRIVATE -O3 -ffast-math)
