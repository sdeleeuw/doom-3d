{ pkgs ? import <nixpkgs> { } }:

pkgs.mkShell {
  packages = with pkgs; [
    gcc
    gnumake
    pkg-config
    curl # tools/fetch-wads.sh
    sdl3
    libGL # libglvnd: EGL and GLES headers and libraries
    stb # stb_image_write: PNG screenshots for checking output without the glasses
    # Model generation tools (epic 05): tools/*.py, run with python3 -I
    (python3.withPackages (ps: [ ps.numpy ps.pillow ]))
  ];
}
