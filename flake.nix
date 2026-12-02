{
  description = "tgg-melee: a native Melee port built from the decompilation";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  # The Rust toolchain, at the nixpkgs revision game/flake.lock pins, so the
  # converter library builds with the toolchain the decomp's tools use
  inputs.nixpkgs-rust.url = "github:NixOS/nixpkgs/0e251e24a4f24e036a084b6b4b2d2491af4167f4";

  outputs =
    { nixpkgs, nixpkgs-rust, ... }:
    let
      system = "x86_64-linux";
      pkgs = import nixpkgs { inherit system; };
      rustPkgs = import nixpkgs-rust { inherit system; };
      # MinGW-w64 GCC (the game needs GCC scalar_storage_order) and a rustc
      # whose sysroot has std for x86_64-pc-windows-gnu
      mingw = pkgs.pkgsCross.mingwW64;
      mingwRustc = rustPkgs.pkgsCross.mingwW64.buildPackages.rustc;
      # Libraries SDL3 opens at runtime.
      runtimeLibs = with pkgs; [
        libx11
        libxcb
        libxcursor
        libxrandr
        libxi
        libxext
        libxscrnsaver
        libxfixes
        libxkbcommon
        wayland
        libdrm
        libgbm
        libdecor
        udev
        dbus
        libpulseaudio
        alsa-lib
        vulkan-loader
        libusb1
      ];
    in
    {
      # Cross-compiling for Windows x86-64 (README.md, Windows):
      #   nix develop .#windows
      devShells.${system} = {
      windows = pkgs.mkShell {
        packages =
          with pkgs;
          [
            mingw.buildPackages.gcc
            cmake
            ninja
            python3
            pkg-config
            curl
            # the converter library, and the native tools the build runs
            gcc15
            rustPkgs.cargo
            elfutils
            # smoke tests
            wineWow64Packages.stable
            xvfb
            xdotool
            imagemagick
            mesa
            # offline shader compilation (host/gfx/shaders)
            glslang
            spirv-cross
            directx-shader-compiler
          ];
        TGG_MINGW_RUSTC = "${mingwRustc}/bin/rustc";
        TGG_MINGW_PTHREADS = "${mingw.windows.pthreads}";
        TGG_MINGW_MCFGTHREAD = "${mingw.windows.mcfgthreads}";
        # Wine's winevulkan loads the host's Vulkan loader; lavapipe is the GPU
        TGG_WINE_LD_LIBRARY_PATH = pkgs.lib.makeLibraryPath [ pkgs.vulkan-loader pkgs.libx11 pkgs.libxcb ];
        TGG_LVP_ICD = "${pkgs.mesa}/share/vulkan/icd.d/lvp_icd.x86_64.json";
        VK_ADD_DRIVER_FILES = "${pkgs.mesa}/share/vulkan/icd.d/lvp_icd.x86_64.json";
        shellHook = ''
          unset NIX_CFLAGS_LINK
        '';
      };

      default = pkgs.mkShell {
        packages =
          with pkgs;
          [
            # The decomp is built and checked with GCC 15
            gcc15
            cmake
            ninja
            binutils
            python3
            pkg-config
            # scripts/release.sh
            patchelf
            # SDL3 Wayland/Vulkan headers (cmake/Sdl3.cmake builds SDL3 statically)
            wayland-scanner
            wayland-protocols
            vulkan-headers
            curl
            # tgg-symbols reads the game's DWARF
            elfutils
            mesa
            libGL
            libxtst
            # The converter (host/convert) and the melee-dat tool
            rustPkgs.cargo
            rustPkgs.rustc
            # Checks scripts against the editor's type file (mods/api/tgg.luau)
            luau-lsp
            # offline shader compilation (host/gfx/shaders)
            glslang
            spirv-cross
            directx-shader-compiler
            libpng
            zlib
          ]
          ++ runtimeLibs;

        LD_LIBRARY_PATH = pkgs.lib.makeLibraryPath runtimeLibs;
        # Append Mesa's lavapipe ICD so headless CI tests (tgg-gfx-smoke) can
        # run Vulkan without a hardware GPU; normal game runs still require a
        # hardware GPU unless TGG_CPU_GPU=1 is set.
        VK_ADD_DRIVER_FILES = "${pkgs.mesa}/share/vulkan/icd.d/lvp_icd.x86_64.json";

        # A buildFHSEnv parent (such as a sandboxed editor) exports
        # NIX_CFLAGS_LINK=-L/usr/lib, which makes the cc-wrapper link the
        # FHS libstdc++ and glibc instead of this shell's.
        shellHook = ''
          unset NIX_CFLAGS_LINK
        '';
      };
      };

      # macOS on Apple silicon (README.md, macOS): the game's C with GCC, the
      # rest with the shell's clang, which knows the SDK
      #   nix develop
      devShells.aarch64-darwin.default =
        let
          darwinPkgs = import nixpkgs { system = "aarch64-darwin"; };
          darwinRust = import nixpkgs-rust { system = "aarch64-darwin"; };
        in
        darwinPkgs.mkShell {
          # macOS 15 SDK for SDL3 / Metal
          buildInputs = [ darwinPkgs.apple-sdk_15 ];
          packages = with darwinPkgs; [
            gcc15
            cmake
            ninja
            python3
            pkg-config
            curl
            sdl3
            zstd
            # scripts/release.sh (Xcode's git shim doesn't work in this shell)
            git
            # The converter (host/convert) and the melee-dat tool
            darwinRust.cargo
            darwinRust.rustc
            # offline shader compilation (host/gfx/shaders)
            glslang
            spirv-cross
            directx-shader-compiler
            libpng
            zlib
          ];
          # cmake/toolchains/macos.cmake picks these up
          TGG_MACOS_GCC = "${darwinPkgs.gcc15}/bin/gcc";
          TGG_MACOS_CLANG_DIR = "${darwinPkgs.stdenv.cc}/bin";
        };
    };
}
