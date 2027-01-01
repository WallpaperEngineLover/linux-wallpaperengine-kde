{
  lib,
  stdenv,
  fetchurl,
  cmake,
  pkg-config,
  python3,
  autoPatchelfHook,
  wayland-scanner,
  binutils,
  glm,
  glfw,
  glew,
  freeglut,
  libGLU,
  libGL,
  libglvnd,
  SDL2,
  lz4,
  zlib,
  ffmpeg,
  mpv-unwrapped,
  libpulseaudio,
  freetype,
  harfbuzz,
  dbus,
  wayland,
  wayland-protocols,
  libxkbcommon,
  xorg,
  gmp,
  nodejs-slim_24,
  nss,
  nspr,
  cups,
  at-spi2-atk,
  at-spi2-core,
  atk,
  libdrm,
  mesa,
  libgbm,
  systemdLibs,
  alsa-lib,
  pango,
  cairo,
  glib,
  expat,
  libva,
  vulkan-loader,
  pipewire,
  qt6,
  src,
  version,
  disableKdeFeatures ? false,
  withEditor ? true,
  # the editor makes the maps of the Quick Effects from a picture with it
  withOnnxRuntime ? false,
  onnxruntime,
}:

let
  # V8 comes from Node.js's shared library like on the distributions (Arch's AUR libnode is the same build).
  # nixpkgs only has a static libv8, whose local-exec TLS can't go into our shared library
  libnode = nodejs-slim_24.overrideAttrs (old: {
    pname = "libnode";
    configureFlags = (old.configureFlags or [ ]) ++ [ "--shared" ];
    doCheck = false;
    doInstallCheck = false;
  });

  # the web helper links nothing but libcef.so, and ld finds the libraries libcef.so needs only through -rpath-link
  cefLibraries = lib.makeLibraryPath (
    [
      glib
      nss
      nspr
      dbus
      atk
      at-spi2-atk
      at-spi2-core
      cups
      libgbm
      expat
      libxkbcommon
      pango
      cairo
      alsa-lib
      systemdLibs
    ]
    ++ (with xorg; [
      libX11
      libXcomposite
      libXdamage
      libXext
      libXfixes
      libXrandr
      libxcb
    ])
  );

  # loaded with dlopen (GL dispatch, Vulkan for CEF, VA-API, the audio backends SDL picks)
  openedAtRuntime = [
    libglvnd
    vulkan-loader
    libva
    libpulseaudio
    pipewire
    alsa-lib
    wayland
    libxkbcommon
  ];

  # the version CMakeLists.txt pins, CMake's DownloadCEF finds the archive already in its folder
  cefVersion = "156.0.14+g4fa4ab5+chromium-156.0.8078.48";
  cefArchive = "cef_binary_${cefVersion}_linux64_minimal.tar.bz2";
  cef = fetchurl {
    url = "https://cef-builds.spotifycdn.com/${lib.replaceStrings [ "+" ] [ "%2B" ] cefArchive}";
    hash = "sha256-QZGskgqRoFLroEr7btgw1HrtRqPiRsQ0ovBiwjWI3Io=";
  };
in
stdenv.mkDerivation {
  pname = "linux-wallpaperengine-kde";
  inherit version src;

  nativeBuildInputs = [
    cmake
    pkg-config
    python3
    autoPatchelfHook
    wayland-scanner
    binutils
  ]
  ++ lib.optional withEditor qt6.wrapQtAppsHook;

  buildInputs = [
    glm
    glfw
    glew
    freeglut
    libGLU
    libGL
    SDL2
    lz4
    zlib
    ffmpeg
    mpv-unwrapped
    libpulseaudio
    freetype
    harfbuzz
    dbus
    wayland
    wayland-protocols
    libxkbcommon
    gmp
    libnode
    nss
    nspr
    cups
    at-spi2-atk
    at-spi2-core
    atk
    libdrm
    mesa
    libgbm
    systemdLibs
    alsa-lib
    pango
    cairo
    glib
    expat
  ]
  ++ (with xorg; [
    libX11
    libXrandr
    libXinerama
    libXcursor
    libXi
    libXxf86vm
    libXcomposite
    libXdamage
    libXext
    libXfixes
    libxshmfence
    libxcb
  ])
  ++ lib.optionals withEditor [
    qt6.qtbase
    qt6.qtwayland
  ];

  runtimeDependencies = map lib.getLib openedAtRuntime;
  # runtimeDependencies reaches programs only, but in the web helper it is libcef.so that opens libEGL
  appendRunpaths = [ (lib.makeLibraryPath openedAtRuntime) ];

  cmakeFlags = [
    (lib.cmakeBool "DISABLE_KDE_FEATURES" disableKdeFeatures)
    (lib.cmakeBool "LWE_DISABLE_EDITOR" (!withEditor))
    (lib.cmakeFeature "CMAKE_BUILD_TYPE" "Release")
    (lib.cmakeFeature "V8_INCLUDE_DIR" "${libnode}/include/node")
    # relative, package_release.sh installs into a prefix of its own
    (lib.cmakeFeature "CMAKE_INSTALL_LIBDIR" "lib")
    (lib.cmakeFeature "CMAKE_EXE_LINKER_FLAGS" "-Wl,-rpath-link,${cefLibraries}")
  ];

  # the CEF wrapper library builds with -Werror and defines its own _FORTIFY_SOURCE
  hardeningDisable = [ "fortify" "fortify3" ];

  preConfigure = ''
    # node installs only the versioned libnode.so.<abi>
    cmakeFlagsArray+=("-DV8_LIBRARY=$(echo ${libnode}/lib/libnode.so.*)")
    mkdir -p build/cef
    ln -s ${cef} build/cef/${cefArchive}
  '';

  # the same file set as the release tarballs, the install tree also carries the vendored libraries' tools
  installPhase = ''
    runHook preInstall
    bash ../tools/package_release.sh . linux-wallpaperengine-kde "$TMPDIR/dist"
    mkdir -p $out/opt $out/bin
    tar -xzf "$TMPDIR/dist/linux-wallpaperengine-kde.tar.gz" -C $out/opt
    ln -s $out/opt/linux-wallpaperengine-kde/linux-wallpaperengine $out/bin/linux-wallpaperengine
    cp -r $out/opt/linux-wallpaperengine-kde/share $out/share
    ${lib.optionalString withEditor ''
      ln -s $out/opt/linux-wallpaperengine-kde/lwe-editor $out/bin/lwe-editor
    ''}
    runHook postInstall
  '';

  # the editor sits next to the engine in opt/, the wrapper puts Qt's plugin path in front of it (the engine itself
  # takes no part of Qt)
  dontWrapQtApps = true;
  # the preview's engine gets a private session bus: the editor starts dbus-daemon from its PATH
  postFixup = lib.optionalString withEditor ''
    wrapQtApp $out/opt/linux-wallpaperengine-kde/lwe-editor --prefix PATH : ${lib.makeBinPath [ dbus ]} ${lib.optionalString withOnnxRuntime "--set-default LWE_ONNXRUNTIME ${lib.getLib onnxruntime}/lib/libonnxruntime.so"}
  '';

  dontStrip = true;

  meta = {
    description = "Wallpaper Engine live wallpapers on Linux, fork of linux-wallpaperengine (started with KDE, now supports most desktops)";
    homepage = "https://github.com/WallpaperEngineLover/linux-wallpaperengine-kde";
    license = lib.licenses.gpl3Only;
    platforms = [ "x86_64-linux" ];
    mainProgram = "linux-wallpaperengine";
  };
}
