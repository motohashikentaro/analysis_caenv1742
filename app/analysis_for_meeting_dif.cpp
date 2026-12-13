// The single-run and all-run difference analyses share one fitting implementation.
#include <filesystem>
#include <iostream>
#include <unistd.h>

int main(int argc, char* argv[]){
    const auto executable = std::filesystem::canonical("/proc/self/exe").parent_path() / "analysis_allrun_extra_data";
    argv[0] = const_cast<char*>(executable.c_str());
    execv(executable.c_str(), argv);
    std::cerr << "Cannot execute " << executable << '\n';
    return 1;
}
