{
  lib,
  stdenv,
  cmake,
  ninja,
  pkg-config,
  qt6,
  kdePackages,
  libvterm-neovim,
  dbus,
  gitMinimal,
  dejavu_fonts,
  makeFontsConf,
  withTests ? false,
}:

let
  qtParts = [
    qt6.qtbase
    qt6.qtdeclarative
    qt6.qtsvg
    qt6.qtwayland
    qt6.qtimageformats # WebP and more, in picture tabs
    kdePackages.kimageformats # AVIF, HEIC, JPEG XL and more
  ];
  folders = prefix: lib.concatMapStringsSep ":" (part: "${lib.getBin part}/${prefix}") qtParts;
  plugins = folders qt6.qtbase.qtPluginPrefix;
  modules = folders qt6.qtbase.qtQmlPrefix;
in
stdenv.mkDerivation {
  pname = "editori";
  # The version is in one place only.
  version = builtins.head (
    builtins.match ".*project\\(Editori VERSION ([0-9.]+) .*" (builtins.readFile ../CMakeLists.txt)
  );

  src = lib.fileset.toSource {
    root = ../.;
    fileset = lib.fileset.unions (
      [
        ../CMakeLists.txt
        ../data
        ../qml
        ../src
        ../third_party
      ]
      ++ lib.optional withTests ../tests
    );
  };

  strictDeps = true;
  nativeBuildInputs = [
    cmake
    ninja
    pkg-config
  ];
  buildInputs = qtParts ++ [
    kdePackages.syntax-highlighting
    libvterm-neovim # what other distributions call libvterm; the libvterm of nixpkgs is something else
  ];

  # Editori adds these places itself. The usual wrapper would put them in the environment instead, and so in
  # that of every shell, task and language server started from Editori.
  cmakeFlags = [
    (lib.cmakeBool "EDITORI_TESTS" withTests)
    (lib.cmakeFeature "EDITORI_QT_PLUGINS" plugins)
    (lib.cmakeFeature "EDITORI_QML_MODULES" modules)
  ];
  dontWrapQtApps = true;
  passthru = { inherit plugins modules; }; # for the development shell

  doCheck = withTests;
  nativeCheckInputs = [
    dbus
    gitMinimal
  ];
  preCheck = ''
    export HOME=$TMPDIR
    export QT_PLUGIN_PATH=${plugins} NIXPKGS_QT6_QML_IMPORT_PATH=${modules}
    export FONTCONFIG_FILE=${makeFontsConf { fontDirectories = [ dejavu_fonts ]; }}
  '';

  meta = {
    description = "Code editor with language servers, git and a terminal, in Tokyo Night colours";
    homepage = "https://github.com/Su0pp/editori";
    license = lib.licenses.gpl3Only;
    platforms = lib.platforms.linux;
    mainProgram = "editori";
  };
}
