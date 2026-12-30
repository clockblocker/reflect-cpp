cmake_minimum_required(VERSION 3.23)
project(lc1_save_replay LANGUAGES C CXX)

find_package(yaml-cpp 0.8.0 EXACT CONFIG REQUIRED)
find_package(Threads REQUIRED)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Only the CPU save/load path is linked. LC1's material validation depends
# on the real GpuTexture::color_space accessor, but creates no device.
set(lc1 "${deps}/lc1/liblc1")
set(sources
  error.cpp
  game/character/bag.cpp
  game/character/character-level.cpp
  game/character/equipment.cpp
  game/character/model-config.cpp
  game/continent/continent.cpp
  game/terrain/terrain.cpp
  game/world/tree.cpp
  scene/animation.cpp
  scene/model-definition.cpp
  scene/model-node.cpp
  vk/render/material.cpp
  vk/resources/gpu-texture.cpp)
list(TRANSFORM sources PREPEND "${lc1}/src/")

# Keep the entire staging, validation and publication code unchanged.
set(original "${lc1}/src/game/session/save.cpp")
file(READ "${original}" text)
string(FIND "${text}" "struct SaveWriter : rfl::yaml::Writer {" begin)
string(FIND "${text}" "// A save file is a sequence of records." end)
if(begin LESS 0 OR end LESS_EQUAL begin)
  message(FATAL_ERROR "Unexpected LC1 SaveWriter definition")
endif()
string(SUBSTRING "${text}" 0 ${begin} before)
string(SUBSTRING "${text}" ${end} -1 after)
set(native "${CMAKE_CURRENT_BINARY_DIR}/native.cpp")
file(CONFIGURE OUTPUT "${native}"
     CONTENT "@before@using SaveWriter = rfl::yaml::Writer;\n\n@after@" @ONLY)

function(replay name rfl writer)
  add_executable(${name} "${writer}" replay.cpp ${sources}
    "${rfl}/src/reflectcpp.cpp" "${rfl}/src/reflectcpp_yaml.cpp"
    "${rfl}/src/rfl/json/Writer.cpp" "${rfl}/src/yyjson.c")
  target_include_directories(${name} PRIVATE "${lc1}/include"
    "${rfl}/include" "${rfl}/include/rfl/thirdparty")
  target_include_directories(${name} SYSTEM PRIVATE
    "${deps}/glm" "${deps}/spdlog/include" "${deps}/vulkan/include"
    "${deps}/vma/VulkanMemoryAllocator-Hpp" "${deps}/stb")
  target_compile_definitions(${name} PRIVATE GLM_ENABLE_EXPERIMENTAL GLM_FORCE_DEPTH_ZERO_TO_ONE)
  target_compile_options(${name} PRIVATE -O2 -ffunction-sections -fdata-sections)
  target_link_options(${name} PRIVATE -Wl,--gc-sections)
  target_link_libraries(${name} PRIVATE yaml-cpp::yaml-cpp Threads::Threads)
endfunction()

replay(candidate "${candidate}" "${native}")
replay(pr814 "${pr814}" "${native}")
replay(control "${release}" "${native}")
replay(format "${candidate}" "${original}")
replay(compact "${compact}" "${native}")

# Use LC1's actual overloads when checking the YAML scalars in isolation.
math(EXPR length "${end} - ${begin}")
string(SUBSTRING "${text}" ${begin} ${length} writer)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/lc1_writer.hpp" "${writer}")
foreach(name IN ITEMS candidate compact pr814 format)
  set(rfl "${${name}}")
  if(name STREQUAL "format")
    set(rfl "${candidate}")
  endif()
  add_executable(${name}_scalars scalars.cpp
    "${rfl}/src/reflectcpp.cpp" "${rfl}/src/reflectcpp_yaml.cpp")
  target_include_directories(${name}_scalars PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated"
    "${rfl}/include" "${rfl}/include/rfl/thirdparty")
  target_link_libraries(${name}_scalars PRIVATE yaml-cpp::yaml-cpp)
endforeach()
target_compile_definitions(format_scalars PRIVATE USE_LC1_WRITER)
