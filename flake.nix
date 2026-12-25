# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
{
  description = "Zarch - port of the Acorn Archimedes game to Linux";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    flake-utils.url = "github:numtide/flake-utils";
  };

  outputs = { self, nixpkgs, flake-utils }:
    flake-utils.lib.eachSystem [ "x86_64-linux" "aarch64-linux" ] (system:
      let
        pkgs = nixpkgs.legacyPackages.${system};
        vrLibraries = pkgs.lib.makeLibraryPath [ pkgs.libuuid pkgs.libglvnd pkgs.vulkan-loader ];
        zarch = pkgs.stdenv.mkDerivation {
          pname = "zarch";
          version = "0.1.0";
          src = self;
          nativeBuildInputs = [ pkgs.cmake pkgs.pkg-config ];
          buildInputs = [ pkgs.sdl3 pkgs.openxr-loader pkgs.libglvnd pkgs.libx11 ];
          cmakeFlags = [ "-DZARCH_OPENXR=ON" ];
          # SteamVR loads these by name from its OpenXR runtime.
          postFixup = "patchelf --add-rpath ${vrLibraries} $out/bin/zarch";
          nativeCheckInputs = [ pkgs.unicorn ];
          doCheck = true;
          meta = {
            mainProgram = "zarch";
            description = "Port of the Acorn Archimedes game Zarch";
            license = [ pkgs.lib.licenses.gpl3Plus pkgs.lib.licenses.asl20 ];
            platforms = pkgs.lib.platforms.linux;
          };
        };
      in {
        packages.default = zarch;
        checks.build = zarch;
        devShells.default = pkgs.mkShell {
          inputsFrom = [ zarch ];
          LD_LIBRARY_PATH = vrLibraries;
          packages = [ pkgs.unicorn (pkgs.python3.withPackages (p: [ p.capstone ])) ];
        };
      });
}
