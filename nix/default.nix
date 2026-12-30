{
  clangStdenv,
  cmake,
  cpptrace,
  fetchFromGitHub,
  glaze,
  ktx-tools,
  lib,
  llvmPackages,
  magic-enum,
  metal-cpp,
  mimalloc,
  ninja,
  openexr,
  openvdb,
  spirv-headers,
  spirv-tools,
  vulkan-headers,
  vulkan-loader,
  vulkan-memory-allocator,
  vulkan-tools,
  zlib,
  zstd,
}:
let
  stdenv = clangStdenv;
  preset = if stdenv.hostPlatform.isDarwin then "rel-metal" else "rel-vulkan";
in
stdenv.mkDerivation {
  pname = "metatron";
  version = "0.3.0";

  src = ../.;

  nativeBuildInputs = [
    cmake
    ninja
  ];

  buildInputs = [
    cpptrace
    (glaze.override {
      enableSSL = false;
      enableInterop = false;
    })
    (ktx-tools.overrideAttrs (
      old: rec {
        version = "5.0.0-rc2";
        src = fetchFromGitHub {
          owner = "KhronosGroup";
          repo = "KTX-Software";
          rev = "v${version}";
          hash = "sha256-Ib8Nnh0/TPwr6QlPewxFbkq/5ke1SRHLQsLcWWf4/Pc=";
        };
        cmakeFlags = [
          "-DKTX_FEATURE_DOC=OFF"
          "-DKTX_FEATURE_TESTS=OFF"
          "-DKTX_FEATURE_TOOLS=ON"
        ];
      }
    ))
    llvmPackages.llvm
    llvmPackages.clang-unwrapped
    magic-enum
    mimalloc
    openexr
    openvdb
    spirv-headers
    spirv-tools
    vulkan-headers
    zlib
    zstd
  ]
  ++ (lib.optionals stdenv.hostPlatform.isLinux [
    vulkan-loader
    vulkan-memory-allocator
    vulkan-tools
  ])
  ++ (lib.optionals stdenv.hostPlatform.isDarwin [
    metal-cpp
  ]);

  cmakeFlags = [
    "--preset ${preset}"
  ];

  buildPhase = ''
    cd ..
    cmake --build build/${preset}
  '';

  installPhase = ''
    cd build/${preset}
    cmake --install . --prefix $out
  '';

  meta = with lib; {
    description = "physically-based path-tracing renderer";
    homepage = "github.com/tsssni/metatron";
    license = licenses.gpl3;
    platforms = platforms.linux ++ platforms.darwin;
  };
}
