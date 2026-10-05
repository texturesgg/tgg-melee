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
      # Libraries aurora's SDL3 and Dawn open at runtime.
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
      devShells.${system}.default = pkgs.mkShell {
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
            # aurora builds SDL3 and fetches prebuilt Dawn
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
          ]
          ++ runtimeLibs;

        LD_LIBRARY_PATH = pkgs.lib.makeLibraryPath runtimeLibs;

        # A buildFHSEnv parent (such as a sandboxed editor) exports
        # NIX_CFLAGS_LINK=-L/usr/lib, which makes the cc-wrapper link the
        # FHS libstdc++ and glibc instead of this shell's.
        shellHook = ''
          unset NIX_CFLAGS_LINK
        '';
      };
    };
}
