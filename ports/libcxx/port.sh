# SPDX-License-Identifier: BSD-2-Clause
# LLVM's C++ runtime: the standard library (libc++), the C++ ABI library
# (libc++abi) and the unwinder that C++ exceptions need (libunwind).
NAME=libcxx
VERSION=18.1.8
llvm=https://github.com/llvm/llvm-project/releases/download/llvmorg-$VERSION
URL=$llvm/runtimes-$VERSION.src.tar.xz
SHA256=9997c2e91e5438e2963306ba5019d85b5384b467535632738d8670ced8f07cb3
EXTRA="$llvm/cmake-$VERSION.src.tar.xz 59badef592dd34893cd319d42b323aaa990b452d05c7180ff20f23ab1b41e837
$llvm/libcxx-$VERSION.src.tar.xz bdecf90be0072bc720fd5c9c8ab061cdb197edd0c8ad3e170dc3e6bfaa49f388
$llvm/libcxxabi-$VERSION.src.tar.xz 256c30d724eeb72713bc08ae1692f53aaf4ebe8a1d662c92bf59e69d6c53dce9
$llvm/libunwind-$VERSION.src.tar.xz c31577d16978b0da0e472ef751f74893a5b459a7ea4a383b75f7ab93cf1e6877
$llvm/llvm-$VERSION.src.tar.xz f68cf90f369bc7d0158ba70d860b0cb34dbc163d6ff0ebc6cfa5e515b9b2e28d"

build() {
	# The runtimes build finds its siblings by their plain names.
	for d in "$srcroot"/*-$VERSION.src; do
		mv "$d" "${d%-$VERSION.src}"
	done
	patch -d "$srcroot" -p1 --quiet < "$portdir/libcxx.patch"
	src=$srcroot/runtimes
	cd "$src"
	cmake_build -DLLVM_ENABLE_RUNTIMES="libunwind;libcxxabi;libcxx" \
	    -DLIBUNWIND_ENABLE_STATIC=OFF -DLIBUNWIND_INCLUDE_TESTS=OFF \
	    -DLIBUNWIND_USE_COMPILER_RT=OFF \
	    -DLIBCXX_ENABLE_TIME_ZONE_DATABASE=OFF \
	    -DLIBCXX_ENABLE_STATIC=OFF -DLIBCXX_INCLUDE_BENCHMARKS=OFF \
	    -DLIBCXX_INCLUDE_TESTS=OFF -DLIBCXX_HAS_MUSL_LIBC=OFF -DLIBCXX_HAS_PTHREAD_API=ON \
	    -DLIBCXXABI_HAS_PTHREAD_API=ON \
	    -DLIBCXX_CXX_ABI=libcxxabi -DLIBCXX_USE_COMPILER_RT=OFF \
	    -DLIBCXXABI_ENABLE_STATIC=OFF -DLIBCXXABI_USE_LLVM_UNWINDER=ON \
	    -DLIBCXXABI_INCLUDE_TESTS=OFF \
	    -DLIBCXXABI_USE_COMPILER_RT=OFF \
	    -DCMAKE_CXX_COMPILER_WORKS=ON -DCMAKE_C_COMPILER_WORKS=ON
}

install() {
	cmake_install
}
