#!/usr/bin/env nu

for tool in [clang-format ruff] {
    if (which $tool | is-empty) {
        error make { msg: $"($tool) not found" }
    }
}

let cxx = (glob "{src,bin}/**/*.{cpp,hpp,h}")
if not ($cxx | is-empty) {
    clang-format -i ...$cxx
}

let py = (glob "scripts/**/*.py")
if not ($py | is-empty) {
    ruff format ...$py
}
