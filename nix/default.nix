{
  astc-encoder,
  bcdec,
  clangStdenv,
  cmake,
  cpptrace,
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
  vulkan-loader,
  vulkan-headers,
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
    (astc-encoder.overrideAttrs (old: {
      cmakeFlags = (old.cmakeFlags or [ ]) ++ [
        "-DASTCENC_SHAREDLIB=ON"
      ];
      postInstall = (old.postInstall or "") + ''
        install -Dm644 ../Source/astcenc.h $out/include/astcenc.h
      '';
    }))
    bcdec
    cpptrace
    (glaze.override {
      enableSSL = false;
      enableInterop = false;
    })
    ktx-tools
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
