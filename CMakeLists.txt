cmake_minimum_required(VERSION 3.20)
project(gpu_particles CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

# --- GLFW ---
FetchContent_Declare(glfw
  GIT_REPOSITORY https://github.com/glfw/glfw.git
  GIT_TAG 3.4)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(glfw)

# --- GLM ---
FetchContent_Declare(glm
  GIT_REPOSITORY https://github.com/g-truc/glm.git
  GIT_TAG 1.0.1)
FetchContent_MakeAvailable(glm)

# --- Dear ImGui (docking) ---
FetchContent_Declare(imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG docking)
FetchContent_MakeAvailable(imgui)

# --- miniaudio (single-header audio: WASAPI loopback + file playback) ---
# the repo has no CMakeLists.txt, so populate only and take the header dir
FetchContent_Declare(miniaudio
  GIT_REPOSITORY https://github.com/mackron/miniaudio.git
  GIT_TAG 0.11.26)
FetchContent_Populate(miniaudio)

add_executable(gpu_particles
  src/main.cpp
  src/audio.cpp
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)

target_include_directories(gpu_particles PRIVATE
  ${imgui_SOURCE_DIR}
  ${imgui_SOURCE_DIR}/backends
  ${miniaudio_SOURCE_DIR})

target_link_libraries(gpu_particles PRIVATE glfw glm::glm)

if(MSVC)
  # /utf-8: source literals contain Cyrillic text; force UTF-8 source+execution charset
  target_compile_options(gpu_particles PRIVATE /O2 /W3 /EHsc /utf-8)
else()
  target_compile_options(gpu_particles PRIVATE -O3)
endif()

# copy shaders next to the executable
add_custom_command(TARGET gpu_particles POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/shaders
          $<TARGET_FILE_DIR:gpu_particles>/shaders)