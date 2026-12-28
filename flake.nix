{
  description = "Bobine, an offline-first desktop media player written in Blood";

  # Commit pinned to the same nixpkgs snapshot used by the other Nix packages.
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/2786a2a72088ecf32aea5b3ec52099e6a7cff78f";

  outputs =
    { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = import nixpkgs { inherit system; };
      bobine = pkgs.callPackage ./packaging/nix/package.nix { };
    in
    {
      packages.${system} = {
        inherit bobine;
        ffmpeg-lgpl = bobine.passthru.ffmpegLgpl;
        blood-pkg-cache = bobine.passthru.bloodPackageCache;
        default = bobine;
      };

      checks.${system}.bobine = bobine;

      formatter.${system} = pkgs.nixfmt;
    };
}
