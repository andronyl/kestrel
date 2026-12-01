# SPDX-License-Identifier: BSD-2-Clause
# LLVM's C++ runtime: the standard library (libc++), the C++ ABI library
# (libc++abi) and the unwinder that C++ exceptions need (libunwind).
NAME=libcxx
VERSION=19.1.7
llvm=https://github.com/llvm/llvm-project/releases/download/llvmorg-$VERSION
URL=$llvm/runtimes-$VERSION.src.tar.xz
SHA256=404c54c2df45a307331eba1372917ec480addf3b77ca9943ed4d7ea445efb08f
EXTRA="$llvm/cmake-$VERSION.src.tar.xz 11c5a28f90053b0c43d0dec3d0ad579347fc277199c005206b963c19aae514e3
$llvm/libcxx-$VERSION.src.tar.xz b736109650ffc750dbdc506483347b3713ded9d0300f48432b820ad66b6a9052
$llvm/libcxxabi-$VERSION.src.tar.xz 4d25125109e3febe1393e9e30f93153333d82b48ce7bed637bd2daf52bf40172
$llvm/libunwind-$VERSION.src.tar.xz 10e650f436bc416674f01b5e01177405886f4d0f0b2568c6808044eacad52ea0
$llvm/llvm-$VERSION.src.tar.xz 96f833c6ad99a3e8e1d9aca5f439b8fd2c7efdcf83b664e0af1c0712c5315910"
DEPENDS=""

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
