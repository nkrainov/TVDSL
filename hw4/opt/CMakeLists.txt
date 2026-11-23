add_library(opt
    src/opt.cpp)
target_include_directories(opt PUBLIC include)
target_link_libraries(opt PUBLIC ir)
target_compile_features(opt PUBLIC cxx_std_20)
target_link_libraries(opt PRIVATE funny_options)
