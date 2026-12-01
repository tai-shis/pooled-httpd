{
  description = "pooled-httpd dev shell (build tools, valgrind, clang-format)";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-26.11";

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in
    {
      # Enter with `nix develop`, then e.g.
      #   make debug && valgrind --leak-check=full --track-fds=yes ./server --quiet
      devShells = forAllSystems (pkgs: {
        default = pkgs.mkShell {
          # mkShell already provides gcc and make
          packages = [
            pkgs.valgrind
            pkgs.clang-tools # clang-format for ./format.sh
            pkgs.curl        # manual requests against ./server
          ];
        };
      });
    };
}
