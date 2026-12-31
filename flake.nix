{
  description = "Editori, a code editor for Linux";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
      ];
      forAll = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in
    {
      packages = forAll (pkgs: rec {
        editori = pkgs.callPackage ./nix/package.nix { };
        default = editori;
      });

      # The same package, with the unit tests built and run.
      checks = forAll (pkgs: {
        tests = pkgs.callPackage ./nix/package.nix { withTests = true; };
      });

      # A build made with CMake here doesn't know where the parts of Qt are, so the shell says so.
      devShells = forAll (
        pkgs:
        let
          inherit (self.packages.${pkgs.stdenv.hostPlatform.system}) editori;
        in
        {
          default = pkgs.mkShell {
            inputsFrom = [ editori ];
            packages = [
              pkgs.dbus
              pkgs.git
            ];
            QT_PLUGIN_PATH = editori.plugins;
            NIXPKGS_QT6_QML_IMPORT_PATH = editori.modules;
          };
        }
      );

      formatter = forAll (pkgs: pkgs.nixfmt);
    };
}
