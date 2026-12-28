#include <metatron/compiler/compile.hpp>
#include <string_view>

namespace mttr {

auto main(int argc, char* argv[]) -> int {
    if (argc < 2) return 1;
    auto cmd = std::string_view{argv[1]};
    if (cmd == "compile") return compile(argc - 1, argv + 1);
    if (cmd == "link") return link(argc - 1, argv + 1);
    return 1;
}

}

auto main(int argc, char* argv[]) -> int {
    return mttr::main(argc, argv);
}
