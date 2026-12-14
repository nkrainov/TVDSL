add_library(jvm
    src/jasmin.cpp
    src/common.cpp
    src/function_codegen.cpp
    src/compile.cpp)
target_include_directories(jvm PUBLIC include)
target_link_libraries(jvm PUBLIC ir)
target_compile_features(jvm PUBLIC cxx_std_20)
target_link_libraries(jvm PRIVATE funny_options)
