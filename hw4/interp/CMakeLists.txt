add_library(interp
    src/interp.cpp)
target_include_directories(interp PUBLIC include)
target_link_libraries(interp PUBLIC ir)
target_compile_features(interp PUBLIC cxx_std_20)
target_link_libraries(interp PRIVATE funny_options)
