# Maintainer: Monopoly-Retro project
# Override _branch in your local copy to test a development branch.
_branch='main'
pkgname=monopoly-git
pkgver=0.9.1
pkgrel=1
pkgdesc='Native Monopoly-style game with SDL3 graphical application'
arch=('x86_64')
url='https://github.com/username227/Monopoly-Retro'
depends=('glibc' 'libgcc' 'libstdc++' 'sdl3')
makedepends=('git' 'cmake' 'ninja')
checkdepends=('catch2')
conflicts=('property-trading-git')
source=("Monopoly-Retro::git+https://github.com/username227/Monopoly-Retro.git#branch=${_branch}")
sha256sums=('SKIP')

pkgver() {
    cd Monopoly-Retro
    local version suffix
    version=$(sed -n 's/^project(.* VERSION \([0-9.]*\) LANGUAGES.*)$/\1/p' CMakeLists.txt)
    suffix=$(sed -n 's/^set(PROPERTY_GAME_VERSION_SUFFIX "\([^"]*\)".*/\1/p' CMakeLists.txt)
    printf '%s%s.r%s.g%s' "$version" "${suffix//-/}" "$(git rev-list --count HEAD)" "$(git rev-parse --short HEAD)"
}

build() {
    cmake -S Monopoly-Retro -B build-Monopoly-Retro -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX=/usr \
        -DBUILD_TESTING=OFF \
        -DPROPERTY_GAME_BUILD_GUI=ON \
        -DPROPERTY_GAME_FETCH_SDL3=OFF \
        -DPROPERTY_GAME_FETCH_CATCH2=OFF \
        -DPROPERTY_GAME_WARNINGS_AS_ERRORS=OFF
    cmake --build build-Monopoly-Retro
}

check() {
    cmake -S Monopoly-Retro -B build-Monopoly-Retro -DBUILD_TESTING=ON
    cmake --build build-Monopoly-Retro
    ctest --test-dir build-Monopoly-Retro --output-on-failure --no-tests=error
}

package() {
    DESTDIR="$pkgdir" cmake --install build-Monopoly-Retro
}
