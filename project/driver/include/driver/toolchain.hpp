#pragma once

#include <filesystem>
#include <vector>
#include <string>

namespace funny::toolchain {

// Инструменты сборки. FunnyBuild.class компилируется при конфигурации вместе с Jasmin
// и лежит в tools_classpath.
struct Tools {
    std::string java = "java";
    std::string tools_classpath;  // FunnyBuild.class + jasmin.jar + runtime java-cup
};

// <Class>.j -> <Class>.class в out_dir.
bool assemble(const Tools& tools, const std::filesystem::path& source, const std::string& class_name,
              const std::filesystem::path& out_dir, std::string& error);

// <Class>.j -> <Class>.jar, внутри только <Class>.class.
bool build_jar(const Tools& tools, const std::filesystem::path& source, const std::filesystem::path& output,
               const std::string& class_name, std::string& error);

}
