cmake_minimum_required(VERSION 3.16)
if(POLICY CMP0091)
  cmake_policy(SET CMP0091 NEW)
endif()
project(hopcell_core CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(SODIUM_DIR)  # the official Windows build of libsodium uses the static runtime
  set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
endif()
option(HOPCELL_SANITIZE "Build with address and undefined-behaviour checks" OFF)

add_library(hopcell_core STATIC src/crypto.cpp src/pass.cpp src/notice.cpp src/join.cpp src/message.cpp src/node.cpp src/tower.cpp src/radio.cpp src/update.cpp src/devices.cpp src/lora.cpp src/mesh.cpp src/handset.cpp src/box.cpp src/speed.cpp src/pact.cpp src/joined.cpp src/scout.cpp src/advert.cpp src/parts.cpp src/signal_map.cpp src/home.cpp src/yourbook_link.cpp)
target_include_directories(hopcell_core PUBLIC include)

# Set SODIUM_DIR on Windows, to the folder that holds include/ and x64/.
if(SODIUM_DIR)
  target_include_directories(hopcell_core SYSTEM PRIVATE "${SODIUM_DIR}/include")
  target_compile_definitions(hopcell_core PRIVATE SODIUM_STATIC)
  target_link_libraries(hopcell_core PUBLIC "${SODIUM_DIR}/x64/Release/v143/static/libsodium.lib")
elseif(VCPKG_TARGET_TRIPLET)
  find_package(unofficial-sodium CONFIG REQUIRED)
  target_link_libraries(hopcell_core PUBLIC unofficial-sodium::sodium)
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium)
  target_link_libraries(hopcell_core PUBLIC PkgConfig::SODIUM)
endif()

if(MSVC)
  target_compile_options(hopcell_core PRIVATE /W4 /WX)
else()
  target_compile_options(hopcell_core PRIVATE -Wall -Wextra -Wconversion -Werror)
  if(HOPCELL_SANITIZE)
    target_compile_options(hopcell_core PUBLIC -fsanitize=address,undefined -fno-sanitize-recover=all)
    target_link_options(hopcell_core PUBLIC -fsanitize=address,undefined)
  endif()
endif()

enable_testing()
add_executable(hopcell_tests tests/tests.cpp)
target_link_libraries(hopcell_tests PRIVATE hopcell_core)
add_test(NAME hopcell_tests COMMAND hopcell_tests)

add_executable(hopcell_node_tests tests/node_tests.cpp)
target_link_libraries(hopcell_node_tests PRIVATE hopcell_core)
add_test(NAME hopcell_node_tests COMMAND hopcell_node_tests)

add_executable(hopcell_handset_tests tests/handset_tests.cpp)
target_link_libraries(hopcell_handset_tests PRIVATE hopcell_core)
add_test(NAME hopcell_handset_tests COMMAND hopcell_handset_tests)

add_executable(hopcell_box_tests tests/box_tests.cpp)
target_link_libraries(hopcell_box_tests PRIVATE hopcell_core)
add_test(NAME hopcell_box_tests COMMAND hopcell_box_tests)

add_executable(hopcell_pact_tests tests/pact_tests.cpp)
target_link_libraries(hopcell_pact_tests PRIVATE hopcell_core)
add_test(NAME hopcell_pact_tests COMMAND hopcell_pact_tests)

# Also tries the app's side of it, as the app itself calls it.
add_executable(hopcell_home_tests tests/home_tests.cpp ../app/native/home.cpp)
target_link_libraries(hopcell_home_tests PRIVATE hopcell_core)
add_test(NAME hopcell_home_tests COMMAND hopcell_home_tests)
add_executable(hopcell_yourbook_link_tests tests/yourbook_link_tests.cpp)
target_link_libraries(hopcell_yourbook_link_tests PRIVATE hopcell_core)
add_test(NAME hopcell_yourbook_link_tests COMMAND hopcell_yourbook_link_tests)
if(UNIX)  # a pretend home, to try the app itself against
  add_executable(hopcell_home_server tests/home_server.cpp)
  target_link_libraries(hopcell_home_server PRIVATE hopcell_core)
endif()

# The network owner's tool: makes the network, keys and notices.
add_executable(hopcell_admin tools/admin.cpp)
target_link_libraries(hopcell_admin PRIVATE hopcell_core)

# For testing other programs against this one. See the reference in the Winternet repository.
add_executable(hopcell_tower_lines tests/tower_lines.cpp)
target_link_libraries(hopcell_tower_lines PRIVATE hopcell_core)
