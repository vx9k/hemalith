{
  description = "hemalith — voxel sandbox in C11 and Vulkan (development shell and package)";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs = { self, nixpkgs }:
    let
      lib = nixpkgs.lib;

      systems = [ "x86_64-linux" "aarch64-linux" ];

      forAllSystems = f:
        lib.genAttrs systems (system:
          f (import nixpkgs {
            inherit system;
            config.allowUnfree = false;
          }));

      # Shared package lists and helpers for the shell and the package.
      mkContext = pkgs:
        let
          # hemalith requires clang 21+; fall back to the default LLVM
          # packages on a nixpkgs that no longer carries llvmPackages_21.
          llvm = pkgs.llvmPackages_21 or pkgs.llvmPackages;
          clangStdenv = llvm.stdenv or pkgs.clangStdenv;

          # Include a package's standard outputs so headers, CMake configs,
          # cmake/pkg-config files and shared libraries are all visible.
          allOutputs = pkg:
            map (name: pkg.${name})
              (lib.filter (name: builtins.hasAttr name pkg) [ "out" "bin" "lib" "dev" ]);

          withOutputs = pkgsList: lib.concatMap allOutputs pkgsList;

          # Avoid adding non-existent /lib entries (and duplicate out paths)
          # to LD_LIBRARY_PATH.
          runtimeOutputs = pkg:
            [ pkg ] ++ lib.optional (builtins.hasAttr "lib" pkg) pkg.lib;

          llvmTools = [
            llvm.clang
            llvm.lld
            llvm.llvm
          ] ++ lib.optional (llvm ? bintools) llvm.bintools;

          commonLibs = with pkgs; [
            vulkan-headers
            vulkan-loader
            libsodium
            enet
            miniupnpc
            sqlite
            zlib
            zlib-ng
            mimalloc
            sdl3
          ];

          baseTools = with pkgs; [
            cmake
            ninja
            pkg-config
            shaderc
          ] ++ llvmTools;

          lintTools = with pkgs; [
            clang-tools
            cppcheck
            glslang
            spirv-tools
            git
            python3
          ];

          # X11, Wayland and audio headers/libraries: SDL3's Linux back ends
          # load these at run time, and HM_DEPS=AUTO builds SDL3 from source
          # when the system copy is older than the pinned release.
          linuxLibs = with pkgs; [
            libx11
            libxext
            libxrandr
            libxcursor
            libxi
            libxfixes
            libxinerama
            wayland
            wayland-protocols
            wayland-scanner
            libxkbcommon
            libdecor
            alsa-lib
            libpulseaudio
            pipewire
            dbus
            mesa
            vulkan-validation-layers
          ];

          linuxTools = with pkgs; [
            xvfb-run
          ];

          shellLibs = commonLibs ++ linuxLibs;

          commonLibraryPath = lib.makeLibraryPath (lib.concatMap runtimeOutputs commonLibs);
          shellLibraryPath = lib.makeLibraryPath
            (lib.concatMap runtimeOutputs (shellLibs ++ linuxTools));
        in {
          inherit
            llvm
            clangStdenv
            allOutputs
            withOutputs
            llvmTools
            commonLibs
            baseTools
            lintTools
            linuxLibs
            linuxTools
            shellLibs
            commonLibraryPath
            shellLibraryPath;
        };

      packageFor = pkgs:
        let
          c = mkContext pkgs;
        in
        c.clangStdenv.mkDerivation {
          pname = "hemalith";
          version = "0.1.0";

          src = ./.;

          nativeBuildInputs = c.withOutputs c.baseTools;

          # HM_DEPS=SYSTEM keeps the Nix build offline and uses nixpkgs'
          # SDL3/mimalloc/SQLite/ENet/miniupnpc instead of FetchContent.
          buildInputs = c.withOutputs c.commonLibs;

          cmakeFlags = [
            "-DHM_DEPS=SYSTEM"
            "-DHM_WERROR=ON"
            "-DHM_CCACHE=OFF"
          ];

          doCheck = true;
          checkPhase = ''
            runHook preCheck
            export LD_LIBRARY_PATH="${c.commonLibraryPath}''${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
            ctest --output-on-failure
            runHook postCheck
          '';

          meta = {
            description = "Voxel sandbox for low-end hardware (C11, Vulkan 1.0)";
            homepage = "https://github.com/vx9k/hemalith";
            license = lib.licenses.agpl3Plus;
            platforms = lib.platforms.linux;
            mainProgram = "hemalith";
          };
        };
    in {
      packages = forAllSystems (pkgs:
        let
          hemalith = packageFor pkgs;
        in {
          inherit hemalith;
          default = hemalith;
        });

      devShells = forAllSystems (pkgs:
        let
          c = mkContext pkgs;
        in {
          default = (pkgs.mkShell.override { stdenv = c.clangStdenv; }) {
            nativeBuildInputs = c.withOutputs (c.baseTools ++ c.lintTools ++ c.linuxTools);
            buildInputs = c.withOutputs c.shellLibs;

            env = {
              LD_LIBRARY_PATH = c.shellLibraryPath;
            };

            shellHook = ''
              validation_layer_dir="${pkgs.vulkan-validation-layers}/share/vulkan/explicit_layer.d"
              if [ -d "$validation_layer_dir" ]; then
                case ":''${VK_LAYER_PATH:-}:" in
                  *":$validation_layer_dir:"*) ;;
                  *) export VK_LAYER_PATH="$validation_layer_dir''${VK_LAYER_PATH:+:$VK_LAYER_PATH}" ;;
                esac
              fi

              echo "hemalith dev shell: $(clang --version | head -n 1)"
              echo "  configure/build: cmake --preset dev && cmake --build --preset dev"
              echo "  tests:           ctest --preset dev"
              echo "  lint:            tools/lint.sh"
              echo "  headless render: VK_ICD_FILENAMES=<lvp_icd json> xvfb-run -a ./build/dev/hemalith --frames 60 --radius 4 --size 640x360 --seed 42 --no-save --validate"
            '';
          };
        });

      formatter = forAllSystems (pkgs:
        if pkgs ? nixfmt-rfc-style then pkgs.nixfmt-rfc-style
        else if pkgs ? nixfmt then pkgs.nixfmt
        else pkgs.alejandra);
    };
}
