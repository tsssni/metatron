#include <metatron/render/renderer/renderer.hpp>
#include <metatron/core/stl/print.hpp>
#include <getopt.h>
#include <mimalloc-new-delete.h>
#include <array>
#include <string>

namespace mttr {

auto main(i32 argc, char* argv[]) -> i32 {
    auto scene = std::string{"./"};
    auto output = std::string{"./result.exr"};

    auto constexpr options = std::array<option, 5>{{
        {"scene", required_argument, nullptr, 's'},
        {"output", required_argument, nullptr, 'o'},
        {"help", no_argument, nullptr, 'h'},
        {"version", no_argument, nullptr, 'v'},
        {nullptr, 0, nullptr, 0},
    }};

    auto usage = [] {
        core::print("usage: mttr-tracer [-s DIR] [-o PATH] [-h] [-v]");
        core::print("  -s, --scene DIR    directory containing scene.json (default: ./)");
        core::print("  -o, --output PATH  result exr image path (default: ./result.exr)");
        core::print("  -h, --help         show this help message");
        core::print("  -v, --version      show version");
    };

    for (auto opt = 0; (opt = getopt_long(argc, argv, "s:o:hv", options.data(), nullptr)) != -1;) {
        switch (opt) {
        case 's':
            scene = optarg;
            break;
        case 'o':
            output = optarg;
            break;
        case 'h':
            usage();
            return 0;
        case 'v':
            core::print("mttr-tracer 0.3.0");
            return 0;
        default:
            usage();
            return 1;
        }
    }

    auto renderer = render::Renderer{};
    renderer.render(scene, output);
    return 0;
}

}

auto main(int argc, char* argv[]) -> int {
    return mttr::main(argc, argv);
}
