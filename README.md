# Monopoly Retro

**Classic property trading. Retro graphics. Modern flexibility.**

Monopoly Retro is an independently developed, native desktop board game combining the familiar experience of Monopoly with retro pixel graphics, configurable rules, strategic computer opponents and modern desktop functionality.

Play a traditional game, experiment with house rules, compete against computer opponents, or watch entire AI-only games unfold at extraordinary speed.

## Inspiration

In 1997, Adam Stevens was developing an implementation of Monopoly for MS-DOS, culminating in version 1.4 in January 1998. In my opinion, it was — and remains — the best and most rule-flexible implementation of Monopoly ever written for a computer.

His original MS-DOS game was the inspiration for Monopoly Retro, and its extensive functionality established the minimum feature requirements for this project. Monopoly Retro aims to carry that spirit forward while expanding its capabilities and bringing the experience to modern operating systems.

![Monopoly Retro gameplay showing four players, property ownership, houses, hotels and the information panels](docs/screenshots/monopoly-retro.webp)

## Features

### Gameplay

- Classic USA and UK boards.
- Two to six human or computer-controlled players.
- Property purchases, auctions, mortgages, houses and hotels.
- Multi-property trades, cash exchanges and counteroffers.
- Configurable Chance and Community Chest card editions.
- Bankruptcy, debt resolution and multiple victory conditions.
- Optional continued solo play after winning.

### Computer opponents

Choose from six AI types:

- **Random** — randomly generated personality and difficulty.
- **Easy** — less sophisticated decision-making.
- **Normal** — balanced strategic gameplay.
- **Hard** — more advanced financial and strategic decisions.
- **Stupid** — deliberately poor decision-making.
- **Custom** — configure your opponent's individual traits, strategic level, property preferences and trading behavior.

Computer opponents evaluate property acquisitions, monopoly formation, defensive purchases, construction, mortgages, liquidity and trading opportunities.

### Customize your game

Play using traditional rules or create your own variations.

Configurable options include:

- Starting cash and property distribution.
- Free Parking payments and jackpots.
- House and hotel availability.
- Construction requirements.
- Income and luxury taxes.
- Jail rules.
- Auction rules.
- Mortgage interest and trading restrictions.
- Game duration and victory conditions.
- Chance and Community Chest editions.

Save your favorite rule configurations as reusable presets. Supported rules can also be modified during a game.

### Optional advanced gameplay

Monopoly Retro includes two optional gameplay mechanics for players who want something beyond traditional Monopoly:

- **Luck Engine:** Adjust a player's luck positively or negatively.
- **Cheating Engine:** Attempt to evade rent payments, detect cheating opponents and challenge suspicious transactions.

Both features are optional and disabled by default.

### Fast Mode

Don't want to wait for computer opponents?

Fast Mode removes artificial delays, animations and sound effects while automatically advancing computer-controlled gameplay. Human players retain control over their own decisions.

Watch entire AI-only games, experiment with different rules, compare AI strategies or dramatically accelerate ordinary gameplay against computer opponents.

During development, Monopoly Retro successfully exceeded **one million moves in a single continuous game**.

### Retro presentation

- Original pixel-art graphics.
- Shaded, three-dimensional player tokens, houses and hotels.
- Color-coded property ownership and player indicators.
- Animated dice and token movement.
- Graphical Chance and Community Chest cards.
- Visual and audio transaction feedback.
- Resizable windows and fullscreen support.
- Configurable gameplay speeds and sound effects.
- Extensive keyboard and mouse controls.

### Save games and statistics

- Save, load, quick-save and automatic saving.
- Resume previous games.
- Persistent player profiles.
- Current and historical game statistics.
- Individual property performance information.
- Player financial and net worth statistics.
- Native `.mretro` saved games.

## Downloads

Monopoly Retro is built for 64-bit Windows and Linux.

Visit the [Releases page](https://github.com/username227/Monopoly-Retro/releases) for release downloads.

| Platform | Installation |
|---|---|
| Windows | Graphical installer or portable ZIP |
| Arch Linux | Native package or PKGBUILD |
| Debian 12 / 13 | DEB package |
| Ubuntu 22.04 LTS | DEB package |
| Ubuntu 24.04 LTS | DEB package |
| Ubuntu 26.04 LTS | DEB package |

### Windows

Download and run the Windows installer.

The installer creates a Start Menu entry and optionally a desktop shortcut. The installed Windows version also includes an integrated update mechanism.

Alternatively, extract `Monopoly-Retro-<version>-Windows-Portable-x64.zip` and launch `monopoly-gui.exe`. No installation is required. The ZIP build uses the normal Windows user-data directory for saves and settings and must be updated manually.

### Arch Linux

Install the downloaded package:

```bash
sudo pacman -U monopoly-retro-*.pkg.tar.zst
```

Arch users can also build the application using the supplied PKGBUILD.

### Debian and Ubuntu

Download the appropriate package for your distribution and install it:

```bash
sudo apt install ./monopoly-retro_*.deb
```

Launch Monopoly Retro from your desktop application menu or by running:

```bash
monopoly-gui
```

## Keyboard shortcuts

Monopoly Retro is designed to be played using either the mouse or keyboard.

| Key | Action |
|---|---|
| Space | Advance gameplay, roll dice or end turn |
| Y / N | Accept or decline |
| B | Buy or sell houses and hotels |
| M | Mortgage or unmortgage properties |
| T | Trade |
| Alt | Reveal menu |
| Esc | Close dialog or exit fullscreen |
| F1 | Help |
| F5 | Quick save |
| F8 | Toggle Fast Mode |
| F9 | Quick load |
| F11 | Toggle fullscreen |
| Ctrl+N | New game |
| Ctrl+O | Load game |
| Ctrl+S | Save game |
| Ctrl+Shift+S | Save As |

Many keyboard shortcuts can be customized.

## Building from source

Monopoly Retro is written in C++20 using SDL3, with a graphical interface separated from its underlying game engine.

### Requirements

- C++20-compatible compiler
- CMake 3.21 or newer
- SDL3 3.2 or newer
- Git
- Catch2 3.8.1 or newer for optional tests

### Build

```bash
git clone https://github.com/username227/Monopoly-Retro.git
cd Monopoly-Retro

cmake -S . -B build \
    -DCMAKE_BUILD_TYPE=Release \
    -DPROPERTY_GAME_BUILD_GUI=ON \
    -DBUILD_TESTING=OFF

cmake --build build --config Release
```

### Run on Linux

```bash
./build/monopoly-gui
```

### Install on Linux

```bash
sudo cmake --install build
```

## Development and testing

Monopoly Retro incorporates a comprehensive automated test suite covering game rules, financial transactions, AI strategy, save-game integrity and graphical interface behavior.

Continuous integration includes:

- Arch Linux Debug and Release builds.
- Ubuntu 22.04, 24.04 and 26.04.
- Debian 12 builds and clean installation tests on Debian 12 and 13.
- Windows Release builds.
- Installer and package validation.
- Cross-version Ubuntu package compatibility testing.

The project also includes a headless engine, command-line utilities and an automated AI game simulator.

## Beta status

Monopoly Retro is a **beta** project.

While the game is feature-rich and has undergone extensive automated and manual testing, bugs and opportunities for improvement remain.

Feedback is particularly welcome regarding:

- AI strategies and trading behavior.
- Gameplay balance.
- Rule combinations.
- Graphical presentation.
- Platform compatibility.

Please report issues through the [GitHub issue tracker](https://github.com/username227/Monopoly-Retro/issues).

## License

The project's original source code is licensed under the GNU General Public License, version 3 only (`GPL-3.0-only`). See [LICENSE](LICENSE) for the complete license text.

## Disclaimer

Monopoly Retro is an independent, unofficial project. It is not affiliated with, endorsed by or sponsored by Hasbro.

MONOPOLY is a trademark of its respective owner. The project uses independently developed code and original graphical and audio assets.
