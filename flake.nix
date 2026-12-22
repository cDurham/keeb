{
  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/278fc0985ac9e8660f513971a9192699f0b63dd1";
    qmk = { url = "github:qmk/qmk_firmware/0.35.2"; flake = false; };
    lufa = { url = "github:qmk/lufa/549b97320d515bfca2f95c145a67bd13be968faa"; flake = false; };
    printf = { url = "github:qmk/printf/c2e3b4e10d281e7f0f694d3ecbd9f320977288cc"; flake = false; };
  };

  outputs = { self, nixpkgs, qmk, lufa, printf }:
    let
      pkgs = nixpkgs.legacyPackages.x86_64-linux;
      d = self.lastModifiedDate;
      s = builtins.substring;
      buildDate = "${s 0 4 d}-${s 4 2 d}-${s 6 2 d}-${s 8 2 d}:${s 10 2 d}:${s 12 2 d}";
    in
    {
      packages.x86_64-linux.default = pkgs.stdenvNoCC.mkDerivation {
        pname = "zeal60-firmware";
        version = "0.35.2";
        src = qmk;
        nativeBuildInputs = [ pkgs.qmk pkgs.which ];
        postPatch = ''
          rm -rf lib/lufa lib/printf
          cp -r ${lufa} lib/lufa
          cp -r ${printf} lib/printf
          cp -r --no-preserve=mode ${self}/keyboards/wilba_tech/zeal60/keymaps/robot keyboards/wilba_tech/zeal60/keymaps/robot
          patchShebangs util
          substituteInPlace lib/python/qmk/cli/generate/version_h.py \
            --replace-fail 'strftime(TIME_FMT)' '"${buildDate}"'
        '';
        buildPhase = ''
          export HOME=$TMPDIR
          make wilba_tech/zeal60:robot SKIP_GIT=yes COLOR=false
        '';
        installPhase = ''
          install -Dm644 wilba_tech_zeal60_robot.hex $out/zeal60.hex
          install -Dm644 .build/wilba_tech_zeal60_robot.elf $out/zeal60.elf
        '';
        dontFixup = true;
      };

      devShells.x86_64-linux.default = pkgs.mkShell { packages = [ pkgs.qmk ]; };
    };
}
