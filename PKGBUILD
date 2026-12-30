# Maintainer: Property Trading project
# Override _branch in your local copy to test a development branch.
_branch='phase-5/5.3-board-presentation'
pkgname=monopoly-git
pkgver=0.1.0
pkgrel=1
pkgdesc='Native Monopoly-style game with SDL3 graphical application'
arch=('x86_64')
url='https://github.com/username227/Monopoly-DOS-RE'
depends=('glibc' 'gcc-libs' 'sdl3')
makedepends=('git' 'cmake' 'ninja' 'catch2')
conflicts=('property-trading-git')
source=("property-trading::git+ssh://git@github.com/username227/Monopoly-DOS-RE.git#branch=${_branch}")
sha256sums=('SKIP')

pkgver() {
    cd property-trading
    printf '0.1.0.r%s.g%s' "$(git rev-list --count HEAD)" "$(git rev-parse --short HEAD)"
}

build() {
    cmake -S property-trading -B build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX=/usr \
        -DBUILD_TESTING=ON \
        -DPROPERTY_GAME_BUILD_GUI=ON \
        -DPROPERTY_GAME_FETCH_SDL3=OFF \
        -DPROPERTY_GAME_FETCH_CATCH2=OFF
    cmake --build build
}

check() {
    ctest --test-dir build --output-on-failure --no-tests=error
}

package() {
    DESTDIR="$pkgdir" cmake --install build
}
