{ pkgs ? import <nixpkgs> { } }:

pkgs.mkShell {
  packages = with pkgs; [
    gcc
    gnumake
    pkg-config
    sdl3
    libGL # libglvnd: EGL and GLES headers and libraries
  ];
}
