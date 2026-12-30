# dolphin-pogue: the program in this folder around Dolphin's core, whose CMakeLists.txt includes this one, and pogue-overlay
# (POGUE_OVERLAY). scripts/build.sh gives the folders.
set(SDL_SHARED OFF)
set(SDL_STATIC ON)
set(SDL_TEST_LIBRARY OFF)
set(SDL_TESTS OFF)
set(SDL_EXAMPLES OFF)
set(SDL_INSTALL OFF)
set(SDL_CAMERA OFF)
set(SDL_TRAY OFF)
set(SDL_DIALOG OFF)
set(SDL_GPU OFF)
set(SDL_RENDER OFF)
add_subdirectory(${CMAKE_SOURCE_DIR}/Externals/SDL/SDL sdl3 EXCLUDE_FROM_ALL)

set(POGUE_OVERLAY_DEMO OFF)
add_subdirectory(${POGUE_OVERLAY} pogue-overlay)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(dolphin-pogue
  banner.cpp bluetooth.cpp common.cpp content.cpp discs.cpp draw.cpp game.cpp gpu.cpp host.cpp input.cpp lan.cpp main.cpp names.c net.cpp pads.cpp peers.c
  saves.cpp script.cpp settings.cpp watch.cpp words.cpp)
target_compile_definitions(dolphin-pogue PRIVATE DOLPHIN_POGUE_VERSION="${DOLPHIN_POGUE_VERSION}"
  NAMES_LIST="${CMAKE_CURRENT_SOURCE_DIR}/player_names.txt")
target_include_directories(dolphin-pogue PRIVATE core ${CMAKE_SOURCE_DIR}/Externals/Vulkan-Headers/include)
target_link_libraries(dolphin-pogue PRIVATE imgui core uicommon pogue-overlay-sdl3 pogue-update SDL3::SDL3 xxhash::xxhash)
# libgcc isn't linked in: with a copy of it inside, a thread that ends is unwound by two copies at once
target_link_options(dolphin-pogue PRIVATE -fuse-ld=lld -pie -static-libstdc++ -Wl,--gc-sections -Wl,--icf=safe -Wl,-z,relro,-z,now)
