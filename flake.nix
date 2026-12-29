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
      simavr = import ./bench/simavr.nix { inherit (pkgs) simavr; };
      buildDate = "${s 0 4 d}-${s 4 2 d}-${s 6 2 d}-${s 8 2 d}:${s 10 2 d}:${s 12 2 d}";
    in
    {
      packages.x86_64-linux.default = pkgs.stdenvNoCC.mkDerivation {
        pname = "zeal60-firmware";
        version = "0.35.2";
        src = qmk;
        nativeBuildInputs = [ pkgs.qmk pkgs.which ];
        hardeningDisable = [ "all" ];
        postPatch = ''
          rm -rf lib/lufa lib/printf
          cp -r ${lufa} lib/lufa
          cp -r ${printf} lib/printf
          rm -r keyboards/wilba_tech/zeal60
          cp -r --no-preserve=mode ${self}/keyboards/wilba_tech/zeal60 keyboards/wilba_tech/zeal60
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

      packages.x86_64-linux.rig = pkgs.runCommandCC "zeal60-rig" { meta.mainProgram = "zeal60-rig"; } ''
        mkdir -p $out/bin
        cc -O2 -I${simavr}/include -I${simavr}/include/simavr ${./bench/rig.c} \
          -L${simavr}/lib -lsimavr -L${pkgs.libelf}/lib -lelf -Wl,-rpath,${simavr}/lib:${pkgs.libelf}/lib \
          -o $out/bin/zeal60-rig
      '';

      checks.x86_64-linux.hot-paths = pkgs.runCommand "zeal60-hot-paths" { } ''
        for scenario in idle type burst chords layer creeps conway suspend nack freeze misfires; do
          (${self.packages.x86_64-linux.rig}/bin/zeal60-rig ${self.packages.x86_64-linux.default}/zeal60.elf $scenario > $scenario.log ||
            echo "FAIL $scenario" >> $scenario.log) &
        done
        wait
        PYTHONDONTWRITEBYTECODE=1 ${pkgs.python3}/bin/python3 ${self}/bench/check_log.py < misfires.log > misfires-read.log ||
          echo "FAIL misfire log" >> misfires-read.log
        tail -n +1 *.log | tee $out
        ! grep -q FAIL $out
      '';

      packages.x86_64-linux.color-sync = pkgs.writeShellScriptBin "zeal60-color-sync" ''
        exec ${pkgs.python3}/bin/python3 ${./color-sync/color_sync.py}
      '';

      packages.x86_64-linux.flash = pkgs.writeShellScriptBin "zeal60-flash" ''
        exec sudo ${pkgs.writeShellScript "zeal60-flash-root" ''
          dfu="${pkgs.dfu-programmer}/bin/dfu-programmer atmega32u4"
          echo "Unplug the keyboard, hold the top-left key and plug it back in."
          until $dfu get >/dev/null 2>&1; do sleep 1; done
          $dfu erase --force &&
            $dfu flash ${self.packages.x86_64-linux.default}/zeal60.hex &&
            $dfu launch &&
            echo "Done."
        ''}
      '';

      nixosModules.default = {
        services.udev.packages = [
          (pkgs.writeTextDir "lib/udev/rules.d/70-zeal60.rules" ''
            SUBSYSTEM=="hidraw", ATTRS{idVendor}=="5a45", ATTRS{idProduct}=="0060", TAG+="uaccess"
          '')
        ];
        systemd.user.services.zeal60-color-sync = {
          wantedBy = [ "graphical-session.target" ];
          partOf = [ "graphical-session.target" ];
          serviceConfig = {
            ExecStart = "${self.packages.x86_64-linux.color-sync}/bin/zeal60-color-sync";
            Restart = "on-failure";
          };
        };
      };

      devShells.x86_64-linux.default = pkgs.mkShell { packages = [ pkgs.qmk ]; };
    };
}
