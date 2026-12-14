# ДКА лексера встраивается в бинарник: пользователю не нужно передавать его отдельно.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../data/dfa_min.txt" FUNNY_DFA_TEXT)
configure_file(src/embedded_dfa.cpp.in ${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_dfa.cpp @ONLY)

# FunnyBuild.class: сборка класса и jar за один запуск JVM (нужны javac и Jasmin).
set(FUNNY_TOOL_CLASSES ${CMAKE_CURRENT_BINARY_DIR}/tools/FunnyBuild.class)
add_custom_command(
    OUTPUT ${FUNNY_TOOL_CLASSES}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/tools
    COMMAND ${Java_JAVAC_EXECUTABLE} -cp "${FUNNY_JASMIN_CLASSPATH}" -d ${CMAKE_CURRENT_BINARY_DIR}/tools
            ${CMAKE_CURRENT_SOURCE_DIR}/tools/FunnyBuild.java
    DEPENDS tools/FunnyBuild.java
    VERBATIM)
# Пайплайн как библиотека: исходники -> IR -> Jasmin -> jar.
add_library(driver
    src/compiler.cpp
    src/toolchain.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_dfa.cpp)
target_include_directories(driver PUBLIC include)
target_link_libraries(driver PUBLIC lexer parser ast sema token ir opt jvm)
target_compile_features(driver PUBLIC cxx_std_20)
target_link_libraries(driver PRIVATE funny_options)
target_compile_definitions(driver PUBLIC FUNNY_TOOLS_CLASSPATH="${FUNNY_TOOLS_CLASSPATH}"
                          FUNNY_RUNTIME_JAR="${CMAKE_CURRENT_SOURCE_DIR}/../runtime/funny-runtime.jar")
target_sources(driver PRIVATE ${FUNNY_TOOL_CLASSES})

add_executable(funnyc src/main.cpp)
target_link_libraries(funnyc PRIVATE driver funny_options)
target_compile_features(funnyc PRIVATE cxx_std_20)
