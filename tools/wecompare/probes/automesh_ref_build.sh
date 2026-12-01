#!/bin/bash
# automesh_ref_build.sh <dir>  - builds OpenCV 4.4.0 (core + imgproc only, static, the version inside resourcecompiler64.exe) and
# automesh_ref.cpp against it: <dir>/automesh_ref, the reference for the automatic puppet mesh (see automesh_compare.py).
# Downloads the 4.4.0 source (89 MB) from GitHub into <dir>/src, about 4 minutes with 6 jobs.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
D=$(mkdir -p "$1" && cd "$1" && pwd)
if [ ! -d "$D/src/modules" ]; then
    mkdir -p "$D/src"
    curl -sL -o "$D/ocv440.tar.gz" https://codeload.github.com/opencv/opencv/tar.gz/refs/tags/4.4.0
    tar xzf "$D/ocv440.tar.gz" -C "$D/src" --strip-components=1
fi
mkdir -p "$D/build"
cd "$D/build"
cmake -G Ninja ../src -DCMAKE_BUILD_TYPE=Release -DBUILD_LIST=core,imgproc -DBUILD_SHARED_LIBS=OFF -DWITH_IPP=OFF -DWITH_OPENCL=OFF \
    -DWITH_TBB=OFF -DWITH_OPENMP=OFF -DWITH_PTHREADS_PF=OFF -DWITH_ITT=OFF -DWITH_EIGEN=OFF -DWITH_LAPACK=OFF -DWITH_PROTOBUF=OFF \
    -DBUILD_PROTOBUF=OFF -DBUILD_TESTS=OFF -DBUILD_PERF_TESTS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_DOCS=OFF -DBUILD_opencv_apps=OFF \
    -DBUILD_JAVA=OFF -DBUILD_opencv_python3=OFF -DBUILD_ZLIB=ON -DCPU_BASELINE=SSE3 -DCPU_DISPATCH= -DENABLE_PRECOMPILED_HEADERS=OFF > cfg.log
nice ninja -j"${JOBS:-6}" opencv_imgproc > build.log
g++ -O2 -std=c++17 -I "$D/src/modules/core/include" -I "$D/src/modules/imgproc/include" -I "$D/build" -I "$D/src/include" \
    "$HERE/automesh_ref.cpp" -o "$D/automesh_ref" lib/libopencv_imgproc.a lib/libopencv_core.a 3rdparty/lib/libzlib.a -lpthread -ldl
echo "$D/automesh_ref"
