#include "driver/toolchain.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace funny::toolchain {

namespace {

namespace fs = std::filesystem;

std::string quote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    return out + "'";
}

int execute(const std::string& cmd) {
    std::cout.flush();
    std::cerr.flush();
    const int status = std::system(cmd.c_str());
#ifdef _WIN32
    return status;
#else
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

}  // namespace

bool run_helper(const Tools& tools, const std::vector<std::string>& args, std::string& error) {
    if (tools.tools_classpath.empty()) {
        error = "build tools are not available: the project was configured without javac and Jasmin";
        return false;
    }
    std::string cmd = quote(tools.java) + " -cp " + quote(tools.tools_classpath) + " FunnyBuild";
    for (const std::string& a : args) cmd += " " + quote(a);
    if (execute(cmd) != 0) {
        error = "Jasmin rejected the generated source";
        return false;
    }
    return true;
}

bool assemble(const Tools& tools, const fs::path& source, const std::string& class_name,
              const fs::path& out_dir, std::string& error) {
    return run_helper(tools, {source.string(), class_name, "--class", out_dir.string()}, error);
}

bool build_jar(const Tools& tools, const fs::path& source, const fs::path& output, const std::string& class_name,
               std::string& error) {
    std::error_code ec;
    const fs::path parent = fs::absolute(output, ec).parent_path();
    if (!parent.empty()) fs::create_directories(parent, ec);
    return run_helper(tools, {source.string(), class_name, "--jar", fs::absolute(output, ec).string()}, error);
}


}
