add_library(sema
    src/sema.cpp)
target_include_directories(sema PUBLIC include)
target_compile_features(sema PUBLIC cxx_std_20)
target_link_libraries(sema PUBLIC ast)
target_link_libraries(sema PRIVATE funny_options)