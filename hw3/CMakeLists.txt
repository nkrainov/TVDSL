cmake_minimum_required(VERSION 3.16)
project(funny LANGUAGES CXX)

set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(FUNNY_SANITIZE "Build with ASan/UBSan" OFF)

add_library(funny_options INTERFACE)
if(MSVC)
  target_compile_options(funny_options INTERFACE /W4)
else()
  target_compile_options(funny_options INTERFACE -Wall -Wextra -Wpedantic)
  if(FUNNY_SANITIZE)
    target_compile_options(funny_options INTERFACE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(funny_options INTERFACE -fsanitize=address,undefined)
  endif()
endif()

add_subdirectory(automata)
add_subdirectory(lexspec)
add_subdirectory(token)
add_subdirectory(lexer)
add_subdirectory(ast)
add_subdirectory(parser)
add_subdirectory(sema)

add_executable(main_ast
    main_ast.cpp)
target_link_libraries(main_ast PUBLIC lexer parser ast sema token)
target_compile_features(main_ast PUBLIC cxx_std_20)
target_link_libraries(main_ast PRIVATE funny_options)

enable_testing()

add_executable(sema_cases tests/sema_tests.cpp)
target_link_libraries(sema_cases PRIVATE lexer parser ast sema token funny_options)
target_compile_features(sema_cases PRIVATE cxx_std_20)
add_test(NAME sema_cases COMMAND sema_cases ${CMAKE_CURRENT_SOURCE_DIR}/data/dfa_min.txt)
