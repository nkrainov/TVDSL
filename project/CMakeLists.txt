cmake_minimum_required(VERSION 3.16)
project(funny LANGUAGES CXX)

set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(FUNNY_SANITIZE "Build with ASan/UBSan" OFF)

enable_testing()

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
add_subdirectory(opt)

find_program(Java_JAVA_EXECUTABLE java)
find_program(Java_JAVAC_EXECUTABLE javac)

set(FUNNY_JASMIN_CLASSPATH "" CACHE STRING
    "Classpath containing jasmin.jar and the java-cup runtime, e.g. /opt/jasmin.jar:/opt/cup.jar")
if(NOT FUNNY_JASMIN_CLASSPATH AND EXISTS "/usr/share/java/jasmin-sable.jar" AND EXISTS "/usr/share/java/cup.jar")
    set(FUNNY_JASMIN_CLASSPATH "/usr/share/java/jasmin-sable.jar:/usr/share/java/cup.jar")
endif()
if(WIN32)
    set(FUNNY_TOOLS_CLASSPATH "${CMAKE_BINARY_DIR}/driver/tools;${FUNNY_JASMIN_CLASSPATH}")
else()
    set(FUNNY_TOOLS_CLASSPATH "${CMAKE_BINARY_DIR}/driver/tools:${FUNNY_JASMIN_CLASSPATH}")
endif()

add_subdirectory(jvm)
add_subdirectory(driver)

# Каталог с примерами программ (копия examples из задания лежит в проекте).
set(FUNNY_PROJECT_EXAMPLES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/examples" CACHE PATH
    "Directory with example programs")

find_program(Gradle_EXECUTABLE gradle)

# funny-tests.jar (tests/): Java-потребитель скомпилированных модулей и исполнитель FunnyRunner.
if(Gradle_EXECUTABLE)
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_SOURCE_DIR}/tests/build/libs/funny-tests.jar
        COMMAND ${Gradle_EXECUTABLE} -q jar
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/tests
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/src/main/java/FunnyModule.java
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/src/main/java/FunnyRunner.java
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/build.gradle
        VERBATIM)
    add_custom_target(funny_tests_jar DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/build/libs/funny-tests.jar)
endif()

if(Java_JAVA_EXECUTABLE AND Java_JAVAC_EXECUTABLE AND FUNNY_JASMIN_CLASSPATH AND Gradle_EXECUTABLE)
    add_executable(jvm_cases tests/jvm_tests.cpp)
    target_link_libraries(jvm_cases PRIVATE driver funny_options)
    target_compile_features(jvm_cases PRIVATE cxx_std_20)
    add_dependencies(jvm_cases funny_tests_jar)
    add_test(NAME jvm_cases COMMAND jvm_cases
        ${CMAKE_CURRENT_BINARY_DIR}/jvm-cases
        ${FUNNY_PROJECT_EXAMPLES_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/build/libs/funny-tests.jar
        ${CMAKE_CURRENT_SOURCE_DIR}/runtime/funny-runtime.jar)
    target_compile_definitions(jvm_cases PRIVATE FUNNY_TOOLS_CLASSPATH="${FUNNY_TOOLS_CLASSPATH}")
else()
    message(WARNING "javac or jasmin-sable.jar + cup.jar not found: funnyc is built, but it cannot produce "
                    "classes and jars until the project is reconfigured with a JDK and -DFUNNY_JASMIN_CLASSPATH")
endif()
