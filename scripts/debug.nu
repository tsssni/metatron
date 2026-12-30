#!/usr/bin/env nu

def --wrapped main [...args: string] {
    let vars = if $nu.os-info.name == "macos" {
        { MTL_DEBUG_LAYER: "1" }
    } else {
        let out = (nix build --no-link --print-out-paths nixpkgs#vulkan-validation-layers | str trim)
        { VK_LAYER_PATH: $"($out)/share/vulkan/explicit_layer.d" }
    }
    with-env $vars {
        if ($args | is-empty) {
            ^nu
        } else {
            ^($args.0) ...($args | skip 1)
        }
    }
}
