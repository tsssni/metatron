#!/usr/bin/env nu

for tool in [clang-format ruff] {
    if (which $tool | is-empty) {
        error make { msg: $"($tool) not found" }
    }
}

let cxx = (glob "{src,bin}/**/*.{cpp,hpp,h}")
let formatted = ($cxx | where { |f|
    (clang-format --dry-run -Werror $f | complete).exit_code != 0
} | each { |f|
    clang-format -i $f
    $f
})
if not ($formatted | is-empty) {
    $formatted | each { print $in } | ignore
}
