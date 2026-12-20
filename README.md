# NBTExplorer for Linux

A native C++ port of the NBTExplorer desktop editor for Minecraft Java Edition. It uses Qt Widgets and zlib. You can open files, folders and worlds, edit NBT tags, search across chunks and save changes in the original compression format.

## Build

Install a C++ compiler, CMake 3.16 or newer, Make, Qt 6 or Qt 5.15 development files, and zlib development files. Choose the command for your distribution.

| Distribution | Install build dependencies |
| --- | --- |
| Void Linux | `sudo xbps-install -S base-devel cmake qt6-base-devel zlib-devel` |
| Debian or Ubuntu | `sudo apt install build-essential cmake qt6-base-dev zlib1g-dev` |
| Fedora | `sudo dnf install gcc-c++ make cmake qt6-qtbase-devel zlib-devel` |
| Arch Linux | `sudo pacman -S --needed base-devel cmake qt6-base zlib` |
| Alpine Linux | `doas apk add build-base cmake qt6-qtbase-dev zlib-dev font-dejavu` |

Alpine provides Qt 6 in its community repository. If you use Qt 5.15, install your distribution's Qt 5 base development package instead. CMake looks for Qt 6 first and falls back to Qt 5.

Run these commands from the directory containing `CMakeLists.txt`.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/nbtexplorer
```

Build on the target distribution so the executable uses the local Qt and C libraries. The icons are bundled into the executable. The original C# source tree and Mono are unnecessary.

## Test and install

The tests create temporary NBT and region files. The editor test uses Qt's offscreen platform plugin and runs without a display.

```sh
(cd build && ctest --output-on-failure)
```

To install the executable, desktop launcher and icon for your account, run the following command.

```sh
cmake --install build --prefix "$HOME/.local"
```

Make sure `$HOME/.local/bin` is on your desktop session's `PATH` so the launcher can find `nbtexplorer`.

## Edit a world

Close the world in Minecraft and back it up before editing. On startup the editor opens `~/.minecraft/saves` if it exists. You can also drag files or folders into the window or pass one or more paths on the command line.

```sh
./build/nbtexplorer "$HOME/.minecraft/saves/My World/level.dat"
./build/nbtexplorer "$HOME/.minecraft/saves/My World/region"
```

Expand a file or chunk to load it. Select a compound or list and choose **Add tag** to insert a child. Double-click a value to edit it. Arrays accept signed decimal values or hexadecimal bit patterns separated by spaces, commas or newlines.

| Shortcut | Action |
| --- | --- |
| Ctrl+O / Ctrl+Shift+O | Open files / open a folder |
| Ctrl+E / F2 | Edit a value / rename a tag |
| Ctrl+X / Ctrl+C / Ctrl+V | Cut, copy or paste tags into the selected container |
| Ctrl+Up / Ctrl+Down | Move a list element |
| Delete | Remove selected tags or chunks |
| Ctrl+F / F3 | Search under the selection / find the next match |
| Ctrl+H | Find tags and confirm each whole-value replacement |
| Ctrl+G | Find a chunk by world block or chunk coordinates |
| Ctrl+S / F5 | Save all modified files / reload the selected source |

An asterisk marks pending changes. Saving replaces each file atomically. A save stops if the file size or modification time has changed on disk. Saving multiple files can leave earlier files saved if a later file fails. The editor does not create backups.

## Formats and limits

- Big-endian NBT in raw, gzip or zlib form, including `.dat`, `.nbt`, `.schematic`, `.schem` and `.litematic` files.
- McRegion `.mcr`, Anvil `.mca` and legacy Cubic Chunks `r2.X.Y.Z.mcr` or `r2.X.Y.Z.mca` regions with 256-byte sectors.
- All standard NBT tag types and the original editor's short-array extension. Use short arrays only with software that understands tag ID 13.
- The editor supports inline raw, gzip and zlib chunks. It cannot edit LZ4 or external `.mcc` chunk payloads, or Bedrock Edition databases.
- Each standalone file or chunk has a 128 MiB NBT limit, one million tags and 512 nesting levels. The limit applies separately to each chunk in a region.
- This port covers the desktop editor. It omits the separate NBTUtil console application and the Windows editor's grouped replacement rules.

## Credits

Based on [NBTExplorer](https://github.com/jaquadro/NBTExplorer) by Justin Aquadro. See [LICENSE.txt](LICENSE.txt) for the MIT license. The application artwork comes from the original project, including [Fugue icons by Yusuke Kamiyamane](https://p.yusukekamiyamane.com/).
