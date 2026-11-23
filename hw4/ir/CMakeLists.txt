add_library(ir
    src/ir.cpp
    src/print.cpp
    src/cfg.cpp)
target_include_directories(ir PUBLIC include)
target_link_libraries(ir PUBLIC ast)
target_compile_features(ir PUBLIC cxx_std_20)
target_link_libraries(ir PRIVATE funny_options)
