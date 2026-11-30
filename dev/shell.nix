# Host-side toolchain for the native simulator build (gcc, SDL2, OpenSSL, curl). Upstream's FHS shell
# (nix/) has none of them. Same nixpkgs revision as nix/flake.lock. Used by `mise run shell`.
let
  lock = (builtins.fromJSON (builtins.readFile ../nix/flake.lock)).nodes.nixpkgs.locked;
  pkgs = import (builtins.fetchTarball {
    url = "https://github.com/NixOS/nixpkgs/archive/${lock.rev}.tar.gz";
    sha256 = lock.narHash;
  }) { };
  libs = with pkgs; [
    SDL2
    openssl
    curl
  ];
in
# gcc 14: later versions default to C23, where QRCode's `typedef bool` no longer compiles.
pkgs.mkShell.override { stdenv = pkgs.gcc14Stdenv; } {
  packages = [ pkgs.pkg-config ] ++ libs ++ map pkgs.lib.getDev libs;
  # Upstream's inner shell overrides NIX_CFLAGS_COMPILE, so say where headers and libraries are
  # with variables it leaves alone. LD_LIBRARY_PATH is for running the built simulator.
  shellHook = ''
    export CPATH=${pkgs.lib.makeSearchPath "include" (map pkgs.lib.getDev libs)}
    export LIBRARY_PATH=${pkgs.lib.makeLibraryPath libs}
    export LD_LIBRARY_PATH=${pkgs.lib.makeLibraryPath libs}''${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
  '';
}
