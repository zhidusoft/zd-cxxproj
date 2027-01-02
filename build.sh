#!/bin/bash

set -e

source /opt/venv/bin/activate

export CXXPROJ_PATH="$( cd "$( dirname "${BASH_SOURCE[0]}" )" && pwd )"
cd ${CXXPROJ_PATH}

# -----------------------------------------
# 处理参数
# -----------------------------------------
CLEAN_BUILD=false

if [[ "$1" == "--clean" ]]; then
    CLEAN_BUILD=true
fi

# 封装成函数，避免重复
# build_module_dir <path> <build dir> [cmake args...]: configure, build and install a module
# in the given build directory under it.
build_module_dir() {
    if [[ $# -lt 2 ]]; then
        echo "build_module_dir: usage: build_module_dir <path> <build dir> [cmake args...]" >&2
        return 1
    fi
    local path="$1"
    local build_dir="$2"
    shift 2
    local module_dir="$CXXPROJ_PATH/$path"

    if [[ ! -d "$module_dir" ]]; then
        echo "========================================"
        echo "Skipping: $path (directory not found)"
        echo "========================================"
        return 0
    fi

    echo "========================================"
    echo "Building: $path    (clean=$CLEAN_BUILD)"
    echo "Extra CMake args: $@"
    echo "========================================"

    cd "$module_dir"

    if [[ -d "$build_dir" && ! -w "$build_dir" ]]; then
        echo "WARN: $path/$build_dir is not writable, fallback to ${build_dir}_user"
        build_dir="${build_dir}_user"
    fi

    if $CLEAN_BUILD; then
        rm -rf "$build_dir"
    fi

    mkdir -p "$build_dir"

    # If a source directory was moved, an existing CMakeCache.txt still points at
    # the old absolute path and CMake will fail or reuse stale paths. Reconfigure
    # from scratch automatically for relocated modules.
    if [[ -f "$build_dir/CMakeCache.txt" ]] && grep -q '^CMAKE_HOME_DIRECTORY:' "$build_dir/CMakeCache.txt"; then
        cached_src=$(grep '^CMAKE_HOME_DIRECTORY:' "$build_dir/CMakeCache.txt" | cut -d= -f2-)
        if [[ "$cached_src" != "$module_dir" ]]; then
            echo "WARN: $path/$build_dir cache points to $cached_src, removing stale build dir"
            rm -rf "$build_dir"
            mkdir -p "$build_dir"
        fi
    fi

    cd "$build_dir"

    cmake .. "$@"
    make -j$(nproc)
    make install

    cd "$CXXPROJ_PATH"
}

# build_module <path> [cmake args...]: the same in the module's build/ directory
build_module() {
    local path="$1"
    shift
    build_module_dir "$path" build "$@"
}

# -----------------------------------------
# 按顺序构建
# -----------------------------------------
# The shared libzce below needs libsrc/liblock. Stop before building anything without it: a host without
# keellock:// credentials looks the same until a module asks for one.
if [[ ! -d "$CXXPROJ_PATH/libsrc/liblock" ]]; then
    echo "ERROR: $CXXPROJ_PATH/libsrc/liblock not found; libzce.so needs it for keellock:// database credentials." >&2
    exit 1
fi
build_module libsrc/libzce -DBUILD_TESTS=ON -DENABLE_ZDB_KEELLOCK=OFF
# libzce.so / libzcepy.so (ymwang78/HostVM#42), which KeelHost links; libzce.a stays for the
# programs that link it statically
# It is built with keellock:// database credentials (ymwang78/libzce#364), which need the klock client
# library of libsrc/liblock. klock goes to a private prefix and into libzce.so only; KeelBase links a
# klock of its own, so the symbols of this copy stay hidden (--exclude-libs). klock_DIR is passed
# because one left in the CMake cache would win over CMAKE_PREFIX_PATH.
KLOCK_SDK="$CXXPROJ_PATH/libsrc/liblock/build-sdk/install"
build_module_dir libsrc/liblock build-sdk -DCMAKE_BUILD_TYPE=Release -DKLOCK_BUILD_DEMO=OFF \
    -DKLOCK_BUILD_GUARDPACK=OFF -DKLOCK_BUILD_TESTS=OFF -DCMAKE_INSTALL_PREFIX="$KLOCK_SDK" \
    -DCMAKE_INSTALL_LIBDIR=lib
build_module_dir libsrc/libzce .build-shared -DBUILD_SHARED_LIBS=ON -DENABLE_ZDB_KEELLOCK=ON \
    -Dklock_DIR="$KLOCK_SDK/lib/cmake/klock" "-DCMAKE_SHARED_LINKER_FLAGS=-Wl,--exclude-libs,libklock.a"
# KeelHost needs the shared libzce alone (ymwang78/KeelHost#47): keelhost.bin is the core, and every
# module below is a plugin of its own in bin/<arch>/modules/<Name>. Neither waits for the other; a
# module built later is loaded by the next instance that starts.
KEELHOST_DIR=hosts/KeelHost
if [[ ! -d "$CXXPROJ_PATH/$KEELHOST_DIR" ]]; then
    echo "ERROR: $CXXPROJ_PATH/$KEELHOST_DIR not found (hosts/HostVM fallback was removed; move the checkout to hosts/KeelHost)." >&2
    exit 1
fi
build_module "$KEELHOST_DIR"
build_module libsrc/libzdl -DBUILD_TESTS=ON
build_module libsrc/libidh -DUSE_CUSTOM_STATIC_LIBS=OFF -DBUILD_TESTS=ON
# TaijiIdent (checked out as modules/TaijiIdent; libident in modules/ident before 2026-11-12): its
# root CMakeLists builds backend/, whose module plugin is still bin/<arch>/modules/ident (vmtype ident).
build_module modules/TaijiIdent
build_module modules/SailCoin
build_module modules/TaijiMPC -DBUILD_TESTS=ON -DENABLE_PYTHON_BINDING=ON
build_module modules/fgw -DFGW_BUILD_TESTS=OFF
# KeelBase (checked out as modules/KeelBase; named modules/tdb before 2026-11-09) on the shared
# libzce (ymwang78/HostVM#45): its plugin bin/<arch>/modules/KeelBase, which carries
# libxds_client.so for FrontSensor and KeelTrace, so it comes before them. KeelHost no longer builds it.
ZCE_SHARED_LIB="$CXXPROJ_PATH/lib/linux_$(uname -m)/libzce.so"
# Its own install rules (libtdb.a, kbase_api.h) go to a private prefix; the plugin installs into
# bin/<arch>/modules/KeelBase by itself.
KBASE_ARGS=(-DBUILD_TESTS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_BENCH=OFF -DKBASE_ZDL_LIBRARY=
           -DCMAKE_INSTALL_PREFIX="$CXXPROJ_PATH/modules/KeelBase/build/install")
build_module modules/KeelBase "${KBASE_ARGS[@]}" -DKBASE_ZCE_LIBRARY="$ZCE_SHARED_LIB" -DZCE_LIBRARY="$ZCE_SHARED_LIB"
# FrontSensor (checked out as modules/FrontSensor; ymwang78/libsoftsensor in modules/softsensor before
# 2026-11): its root CMakeLists builds backend/, whose module plugin is bin/<arch>/modules/FrontSensor
# (vmtype FrontSensor; modules/SoftSensor before, removed by its install step).
build_module modules/FrontSensor
build_module modules/KeelTrace -DKEELTRACE_BUILD_PLUGIN=OFF
build_module modules/KeelSim -DKEELSIM_BUILD_PLUGIN=OFF
# KeelTask (modules/KeelTask): its root CMakeLists builds backend/ only (plugin/ is KeelDeck's), whose
# module plugin is bin/<arch>/modules/KeelTask (vmtype KeelTask), with keeltask-run and ktask_runner.py
# next to it; keeltaskctl goes into bin/<arch>/. It needs the static libzce and libzdl and the shared
# libzce from above.
build_module modules/KeelTask
build_module tools/zGen

#cd $KEELHOST_DIR/dist/debian
#./x_package.sh keelhost
