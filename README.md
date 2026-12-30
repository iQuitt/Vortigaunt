
<img src="src/resources/app2.png" alt="Vortigaunt" width="110" align="right">

# Vortigaunt

[![License](https://img.shields.io/badge/license-GPLv3%20%2B%20terms-blue.svg)](ADDITIONAL-TERMS.md)
[![GitHub Stars](https://img.shields.io/github/stars/iQuitt/Vortigaunt?style=social)](https://github.com/iQuitt/Vortigaunt)
[![GitHub Issues](https://img.shields.io/github/issues/iQuitt/Vortigaunt)](https://github.com/iQuitt/Vortigaunt/issues)
[![Version](https://img.shields.io/badge/version-2.0.0-green.svg)](https://github.com/iQuitt/Vortigaunt/releases)
![Qt Version](https://img.shields.io/badge/Qt-6.8+-41CD52?style=flat&logo=qt&logoColor=white)
[![Discord](https://img.shields.io/discord/1463565216485867622?style=flat&logo=discord&logoColor=white&label=discord&color=5865F2)](https://discord.gg/PZ9JzgHHKa)


## What is Vortigaunt?

Vortigaunt is a Porting tool for Goldsource engine.

This Project Main Purpose is Convert game assets from various engines to GoldSrc format for easy porting and modding.

## Features

Every tool opens as a tab in one window, with its commands in the ribbon on top. Files opened from Explorer go to their own tab,
and Convert runs in the background and can be stopped.

### Model Viewer
- **View GoldSrc models** - Cameras, scene, body parts, textures, model data, bone controllers, bones, attachments, hitboxes
  and transformation panels, with a console.
- **Edit while viewing** - Add or remove attachments, rename sequences, name unnamed parts, reduce polygons and split
  body parts that are over the limits on save
- **UV Map Editor** - Edit the UV map, and fix it when textures are imported
- **SMD and QC preview** - Open an SMD or QC and see the parts joined and the animations played before compiling
- **Effects** - Muzzle flashes and shells, animated bounds and a mouth that follows the sound
- **Double-sided faces** - Render the unseen side of a mesh
- **Warnings** - A model with more than 4 attachments gives a warning, because the game keeps four per entity

### Model Compiler and Decompiler
- **Vortigaunt StudioMDL** (Only Windows) - Vortigaunt comes with its own `studiomdl`, built from the Half-Life 1 SDK:
  - Reads BMP, PNG, TGA and JPEG textures and reduces them to 256 colors
  - Splits a body part over the vertex, normal or triangle limit into extra body parts
  - Errors show the file and line they come from, and how to fix them
  - The changes are listed in [tools/studiomdl/README.md](tools/studiomdl/README.md). Settings can switch to your own studiomdl.
- **MDL Decompiler** - Decompile GoldSrc models to SMD, animation SMDs, BMP textures and a QC that compiles back
- **Decompile and Compile panels** - Work through a list of models or QC files from the Tools tab. The options and studiomdl
  flags are saved, and the context menu uses them too. The 90 degree turn studiomdl keeps from Quake can be undone in the SMDs,
  and a model can be mirrored
- **Explorer Context Menu** (Only Windows) - Compile, decompile and view models from the right-click menu of
  .mdl, .qc, .fbx and .glb files. Register it in Settings.

### Animation
- **Animation Retargeting** - Retarget motions from FBX, GLB, SMD and MDL onto a GoldSrc model's skeleton, also between
  different skeletons
- FBX and GLB files without a mesh are written as a skeleton SMD

### Model Exports
- **LTB to SMD** (Only Windows) - Export LithTech Models to Valve SMD with Animations and Bone [Watch Video](https://youtu.be/I2yra8eqjds?t=18)
- **FBX/GLB/OBJ to SMD** - Export meshes to SMD, with their bones and animations when the file has them
- **v_ to p_ / w_ model** - Make the p_ and w_ models of a weapon from its v_ model, and see the p_ model in the hands of a
  player model (Counter-Strike, Half-Life, Sven Co-op)
- **Plugins** - More model formats to SMD through plugins: a plugin is `plugins/<name>/<name>.dll` next to the program,
  written against [src/plugin/VortigauntPlugin.h](src/plugin/VortigauntPlugin.h). `VortigauntTool -plugins` lists them.
- **DFF to SMD** - Export GTA San Andreas Models to Valve SMD with Bones, Textures (TXD) and QC
  - Vehicles get bodygroups for their extras and damaged parts, controllers for wheels and steering, and attachments (exhaust, lights, seat)
  - IFP (San Andreas) animations to SMD
  - GTA III and Vice City files are read by the same code but are not tested yet

### Textures
- **DTX Viewer & Extract** (Only Windows) - View and Extract LithTech Engine textures
- **WAD Maker** - Create and Edit Wad file. You can add JPG/DDS/PNG files to WAD file. Vortigaunt will convert to BMP. [Open Image](https://i.hizliresim.com/niplzjf.png)
- **VTF Viewer** - View and Extract Valve VTF files

### Game Archive Files
- **REZ File** - Extract and browse LithTech REZ archives
- **PAK File** - Extract and browse PAK files from Counter Strike Online
- **NAR File** - Extract and browse the NAR archives of the first Counter Strike Online releases, together with PAK files
- **XFS File** - Extract and browse XFS files from Wolfteam (it May work other Softynx games etc: Rakion) [Watch Video](https://youtu.be/lNnPhTMf2fs)
- **GMA File** - Extract and browse Garry's Mod GMA files
- **VPK File** - Extract and browse Valve VPK files
- **UnityFS** - Extract UnityFS and Unity Assets
- **IMG File** - Extract and browse GTA San Andreas IMG archives

### Sprite Management
- **Sprite Viewer** - View, edit, and create GoldSrc sprites [Watch Video](https://youtu.be/q3DvdgdLPls)
- **CSO/CSN/CSOL Sprite Fix** - Extract DDS-based sprites (v3) to GoldSrc format (v2)
- **Create Sprite from Image** - Create Sprites (v2 and v3) from different images (PNG, JPG, BMP, TGA)
- **LithTech Sprite View** (Only Windows) - View Lithtech Engine sprite and Extract as Goldsrc Sprite)
- **HUD Sprite** - Make a 640hud sprite and its txt file by rendering a model. Any model works; for a weapon, its w_ or p_
  model shows it whole

### Other
- **League of Legends Integration** - Download champion models without installing the game Via [Khada](https://modelviewer.lol/)
  - The logic is simple. Vortigaunt will download and start displaying your chosen model from Khada, and you can quickly convert it to SMD, including textures, bones, and animations. [Watch Video](https://youtu.be/45ddtHjq5Cg)
- **Steam Workshop Downloader** - Download Steam Workshop items

- Convert MP3/OGG to WAV (16 Bit Resolution, 22050 Sampling rate and Mono Channel), from the Convert list too
- DTX Thumbnail Extension.
	- View DTX files as thumbnails in Windows Explorer
	- View VTF Files as thumbnails in Windows Explorer

### Supported Languages
- English
- Turkish
- Spanish by [Maikolartzx](https://hizliresim.com/tcbinbd) 
- Polish by [Majne](https://hizliresim.com/fxnpkbr)
- Simplified Chinese by [Kiana Kaslana](https://hizliresim.com/ite6p2hmv)
- Hindi by [Ryu](https://hizliresim.com/x8ybw7pqy)
- Bahasa Indonesia by [illucescentecreatione](https://hizliresim.com/vwgyxxqe9)
- Arabic by [MOnster_me](https://hizliresim.com/h1ucushew)

## Support the Project

If you find Vortigaunt useful and want to support its development:

[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-Support-yellow.svg?style=for-the-badge&logo=buy-me-a-coffee)](https://www.buymeacoffee.com/iQuit (https://github.com/iQuitt))

## Requires for building
### Windows

| Component | Details |
|-----------|---------|
| **Visual Studio 2019/2022/2026** | [Download](https://visualstudio.microsoft.com/downloads/) - Select "Desktop development with C++" |
| **Qt 6.8+** | [Qt Online Installer](https://www.qt.io/download-qt-installer) - Select MSVC 2019/2022 64-bit + Qt Multimedia |
| **CMake 3.15+** | [Download](https://cmake.org/download/) or included with Visual Studio |

### Linux (Ubuntu/Debian)
```bash
sudo apt install -y \
  build-essential cmake ninja-build \
  qt6-base-dev qt6-tools-dev qt6-multimedia-dev \
  qt6-l10n-tools libgl1-mesa-dev libxkbcommon-dev
```


## Building
Clone The Source Code: ````git clone https://github.com/iQuit (https://github.com/iQuitt)/Vortigaunt````
### Windows 
```bash

cmake -B build -G "Visual Studio 17 2022" -A x64

cmake --build build --config Release

````

### Linux
```bash
mkdir build && cd build

cmake .. -DCMAKE_BUILD_TYPE=Release

cmake --build . -j$(nproc)

```

Special Thanks To:
- Luís Leite for Counter Strike Online PAK (https://git.sr.ht/~leite/cso-pak)
- Kungfulon for Crossfire REZ  (https://gist.github.com/kungfulon/dfa49323eb7a55db964f10174e57c19f)
- Luigi Auriemma for XFS logic (https://aluigi.altervista.org/bms/xenesis.bms)
- YoungFine0825 for LTB2FBX and DTX to TGA (https://github.com/YoungFine0825/LTB2FBX)
- nolith for Lithtech REZ (https://github.com/no-lith/RezExtract)
- SamVanheer for HLAM (https://github.com/SamVanheer/HalfLifeAssetManager)
	- Khada for League of Legends Model Viewer (https://modelviewer.lol/)
- aap for librw, used to read GTA DFF and TXD files (https://github.com/aap/librw)
- SmilexGamer for NARTools, and Da_FileServer for the original NARTools, the Counter Strike Online NAR format (https://github.com/SmilexGamer/NARTools)

## License

Vortigaunt is free software under the [GNU General Public License v3](LICENSE) (GPL-3.0-only),
with the additional terms in [ADDITIONAL-TERMS.md](ADDITIONAL-TERMS.md): keep the attribution,
mark modified versions, and do not use the Vortigaunt name or logo for a work based on it.
Third-party libraries keep their own licenses.
