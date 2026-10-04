{
  description = "tgg-melee: a native Melee port built from the decompilation";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { nixpkgs, ... }:
    let
      system = "x86_64-linux";
      pkgs = import nixpkgs { inherit system; };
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
            # aurora builds SDL3 and fetches prebuilt Dawn
            wayland-scanner
            wayland-protocols
            vulkan-headers
            curl
            mesa
            libGL
            libxtst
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
