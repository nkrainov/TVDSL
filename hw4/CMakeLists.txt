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
add_subdirectory(ir)
add_subdirectory(interp)
add_subdirectory(opt)
add_subdirectory(regalloc)


add_executable(main_ir
    main_ir.cpp)
target_link_libraries(main_ir PUBLIC lexer parser ast sema token ir interp opt regalloc)
target_compile_features(main_ir PUBLIC cxx_std_20)
target_link_libraries(main_ir PRIVATE funny_options)

enable_testing()

add_executable(ir_cases tests/ir_tests.cpp)
target_link_libraries(ir_cases PRIVATE lexer parser ast sema token ir interp opt regalloc funny_options)
target_compile_features(ir_cases PRIVATE cxx_std_20)
add_test(NAME ir_cases COMMAND ir_cases ${CMAKE_CURRENT_SOURCE_DIR}/data/dfa_min.txt)
