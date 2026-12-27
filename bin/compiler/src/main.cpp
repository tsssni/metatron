#include <getopt.h>
#include <array>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace mtt {

auto compile(int argc, char* argv[]) -> int;

auto link(int argc, char* argv[]) -> int {
    auto output = std::string{};
    auto embed = std::string{};

    auto constexpr options = std::array<option, 3>{{
        {"output", required_argument, nullptr, 'o'},
        {"embed", required_argument, nullptr, 'e'},
        {nullptr, 0, nullptr, 0},
    }};

    for (auto opt = 0; (opt = getopt_long(argc, argv, "o:e:", options.data(), nullptr)) != -1;) {
        switch (opt) {
        case 'o':
            output = optarg;
            break;
        case 'e':
            embed = optarg;
            break;
        default:
            return 1;
        }
    }

    auto inputs = std::vector<std::string>{};
    for (auto i = optind; i < argc; ++i)
        inputs.emplace_back(argv[i]);

    if (!output.empty()) {
        auto out = std::ofstream{output, std::ios::binary | std::ios::trunc};
        if (!out) return 1;
    }
    if (!embed.empty()) {
        auto out = std::ofstream{embed, std::ios::binary | std::ios::trunc};
        if (!out) return 1;
    }

    return 0;
}

auto main(int argc, char* argv[]) -> int {
    if (argc < 2) return 1;
    auto cmd = std::string_view{argv[1]};
    if (cmd == "compile") return compile(argc - 1, argv + 1);
    if (cmd == "link") return link(argc - 1, argv + 1);
    return 1;
}

}

auto main(int argc, char* argv[]) -> int {
    return mtt::main(argc, argv);
}
