add_library(regalloc
    src/regalloc.cpp)
target_include_directories(regalloc PUBLIC include)
target_link_libraries(regalloc PUBLIC ir)
target_compile_features(regalloc PUBLIC cxx_std_20)
target_link_libraries(regalloc PRIVATE funny_options)
