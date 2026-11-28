# psx-rom-reader
Reads assets in a PSX rom. The repository is organized as a CMake superproject containing a C99 library (`lib/`), a command line viewer (`viewer-cli/`), and a Dear ImGui library (`imgui/`). The GUI viewer (`viewer-gui/`) uses SDL3 and OpenGL.

Supports `.iso` (2048), raw `.bin`/`.img` (2352 / 2336 byte sectors), `.cue`/BIN and optionally `.chd` images, ISO9660 browsing/extraction, TIM texture decoding, CD-XA ADPCM audio decoding, STR movie (MDEC v2/v3) frame decoding, and TMD 3D model parsing with glTF/GLB/OBJ export.

XA audio needs Mode 2 subheaders, available in raw BIN/CUE and supported CHD images; plain `.iso` files drop them. STR video also works on `.iso`.

## Build everything
```sh
cmake -S . -B build
cmake --build build
```

The root project builds the library, ImGui, and both viewers by default. CMake fetches SDL3 when configuring ImGui. To configure without either viewer, pass `-DPSXROM_BUILD_CLI=OFF -DPSXROM_BUILD_GUI=OFF`; when fetched as a dependency, both viewers are disabled by default.

## Build the GUI viewer
```sh
cmake -S . -B build -DPSXROM_BUILD_GUI=ON
cmake --build build --target psxview-gui
build/viewer-gui/psxview-gui
build/viewer-gui/psxview-gui game.bin
```

The image path is optional; when supplied, the viewer opens the disc and displays its files and directories as an expandable tree. Select a file to see its path, size, and starting sector. TIM files also show texture and palette details, and selecting one opens a texture viewer with palette selection and zoom; TMD and Digimon World MMD files show object and triangle counts (quads are split into triangles; lines and sprites are skipped). Selecting an MMD also opens a model viewer: drag to rotate and use the zoom slider to inspect it. Matching Digimon World US models use the executable's skeleton and the first animation's initial pose, plus the corresponding texture from `ALLTIM.TIM`; otherwise the viewer reports missing assets and shows unposed or untextured geometry. Animations are not played, and the counts describe unposed geometry. Digimon World MAP files show their background grid, camera, and resource counts; TFS files show their recorded grid, tile count, and palette count; VHB files show their chunk layout and first sound chunk's VAB program, tone, and sample counts. The GUI project uses the sibling `imgui/` and `lib/` projects. Its first configure fetches SDL3 with CMake FetchContent. To configure only the standalone GUI project, use `cmake -S viewer-gui -B build-viewer-gui`.

To enable CHD, configure with `-DPSXROM_ENABLE_CHD=ON`. CMake fetches a pinned
[libchdr](https://github.com/rtissera/libchdr) and its bundled codecs; the
default OFF setting needs no network or external libraries. When using
FetchContent, set this option before `FetchContent_MakeAvailable(psxrom)`.
For an offline CHD-enabled build, point CMake's `FETCHCONTENT_SOURCE_DIR_LIBCHDR`
at a checkout of the pinned libchdr revision.

The Linux configure presets also have CHD-enabled variants. For example:

```sh
cmake --preset linux-debug-clang-chd
cmake --build build/linux-debug-clang-chd
build/linux-debug-clang-chd/viewer-cli/psxview-cli game.chd info
```

Replace `debug` with `release` or `clang` with `gcc` as needed. The original
presets keep CHD disabled by default.

Pass the `.cue` or `.chd` path to any viewer command or `psxrom_disc_open`.
Both expose the first data track only; subsequent audio tracks are not exposed.
CUE files must reference a BINARY file and a supported first data track.
CHD support currently requires a CD image with a raw MODE1 or MODE2 first
track; parent/differencing CHDs and other track formats are unsupported.
CHD is decoded in memory a hunk at a time, without extracting an image to disk.
Disabled or unsupported CHD images return `PSXROM_ERR_UNSUPPORTED`.

## Use the library via CMake FetchContent
```cmake
include(FetchContent)
FetchContent_Declare(psxrom
    GIT_REPOSITORY https://github.com/rcdavis/psx-rom-reader.git
    GIT_TAG main)
FetchContent_MakeAvailable(psxrom)
target_link_libraries(my_app PRIVATE psxrom::psxrom)
```
When fetched as a dependency, the CLI is disabled by default.

The library can also be configured directly with `cmake -S lib -B build-lib`. For development, the CLI's CMake project can be configured independently with `cmake -S viewer-cli -B build-viewer-cli`; it uses the sibling `lib/` project.

```c
#include <psxrom/psxrom.h>
psxrom_disc *d; psxrom_disc_open("game.bin", &d);
psxrom_entry e; psxrom_find(d, "/SYSTEM.CNF", &e);
uint8_t *data; size_t n; psxrom_read_file(d, &e, &data, &n);
```

## CLI commands
```
build/viewer-cli/psxview-cli game.bin info
build/viewer-cli/psxview-cli game.bin ls
build/viewer-cli/psxview-cli game.bin tims
build/viewer-cli/psxview-cli game.bin hex /SYSTEM.CNF
build/viewer-cli/psxview-cli game.bin extract /DIR/FILE.TIM out.tim
build/viewer-cli/psxview-cli game.bin extract-all out/
build/viewer-cli/psxview-cli game.bin tim /DIR/ICON.TIM icon.bmp [palette]
build/viewer-cli/psxview-cli game.bin tim-all textures/
build/viewer-cli/psxview-cli game.bin xa-list /MOVIE/OP1.STR          # XA audio streams (file/channel)
build/viewer-cli/psxview-cli game.bin xa /MOVIE/OP1.STR 1 1 out.wav    # decode one stream to WAV
build/viewer-cli/psxview-cli game.bin xa-all /MOVIE/OP1.STR audio/
build/viewer-cli/psxview-cli game.bin str-info /MOVIE/OP1.STR
build/viewer-cli/psxview-cli game.bin str-frame /MOVIE/OP1.STR 100 frame.bmp
build/viewer-cli/psxview-cli game.bin str-frames /MOVIE/OP1.STR frames/ [first] [count]
build/viewer-cli/psxview-cli game.bin str-y4m /MOVIE/OP1.STR op1.y4m       # uncompressed YUV4MPEG2 video, no ffmpeg needed
build/viewer-cli/psxview-cli game.bin str-convert /MOVIE/OP1.STR op1.webm  # video + XA audio; format chosen by extension
build/viewer-cli/psxview-cli game.bin tmd /DOOR/DOOR00.TMD door.glb      # summary + export; format by extension: .glb .gltf .obj
build/viewer-cli/psxview-cli game.bin tmd-all models/ [glb|gltf|obj]      # every .TMD on the disc (default glb)
build/viewer-cli/psxview-cli game.bin mmd-list                              # Digimon World models (US SLUS_010.32 only)
build/viewer-cli/psxview-cli game.bin mmd AGUM agumon.glb                   # posed + textured model, by name or index
build/viewer-cli/psxview-cli game.bin mmd-all models/ [glb|gltf|obj]        # every Digimon model
build/viewer-cli/psxview-cli game.bin map /MAP/MAP1/MAYO01.MAP [prefix]      # describe a map; PNG per palette
build/viewer-cli/psxview-cli game.bin map-all maps/ [palette]                # every map background (default palette 0)
```

`str-convert` pipes frames into `ffmpeg` (must be in `PATH`) and muxes the first XA audio stream found in the movie, offset by its sector distance from the first video frame. Y4M files are large (about 300 MB for a two-minute movie); the frame rate is derived from sector spacing since STR files don't store it.

## Library API (media)
```c
psxrom_xa_scan / psxrom_xa_decode   /* CD-XA ADPCM -> interleaved 16-bit PCM */
psxrom_str_open / psxrom_str_next_frame / psxrom_mdec_decode   /* STR -> RGBA frames */
psxrom_disc_read_raw                /* Mode 2 subheader + payload of a sector */
```
Notes: MDEC bitstream version 3 was verified against a real disc; version 2 follows the hardware layout but is untested. Decoding uses a floating-point IDCT, so output is visually correct but not bit-exact with the console.

### TMD notes

`psxrom_tmd_parse` handles standard TMD files (id `0x41`, non-fixed addresses): flat/Gouraud, textured/untextured triangles and quads (quads are split in two). Lines and sprites are skipped. Export (glTF 2.0 `.glb`/`.gltf`, or OBJ) negates Y and Z so models are upright, with one mesh per TMD object carrying positions, normals, vertex colours and UVs. `.gltf` embeds its data as a base64 URI. UVs are per texture page; no VRAM texturing or materials are produced.

### Digimon World `.MMD` models

An MMD is `[tmd offset = 8][animation offset]`, then a standard TMD, then an animation section. The TMD holds one object per body part; the skeleton (which object each node draws and its parent) and the bone counts live in tables in the US executable, so `psxrom_dw1_load_digimon` reads `SLUS_010.32` and other regional executables are not supported. Textures are the matching 0x4800-byte 4bpp TIM in `/CHDAT/ALLTIM.TIM`; a face's palette is its CLUT row minus the TIM's CLUT row.

`psxrom_mmd_parse` poses the skeleton from the first animation's initial frame (per node: optional scale, XYZ Euler rotation in 1/4096 turns, translation) and merges the parts into one object; this is what `.obj` export uses. `psxrom_mmd_load` instead keeps the bones and runs each animation's keyframe/loop script into per-keyframe poses (`psxrom_mmd_anim`, 20 samples per second of game time).

`mmd`/`mmd-all` with a `.glb`/`.gltf` extension export a node per bone with a PNG-textured material per palette and one glTF animation per MMD animation (`anim<N>`, with `frames`, `loopStart` and `loopEnd` in `extras`). Channels that never leave the rest pose are omitted. Not exported: texture animations (blinking) and sounds. Format knowledge is from SydMontague's [DW1ModelConverter](https://github.com/Operation-Decoded/DW1ModelConverter).

### Digimon World `.MAP` / `.TFS` maps

Areas are pre-rendered 2D backgrounds, not 3D geometry. A `.TFS` is `u16 width, u16 height, u32 palette count`, that many 256-entry 15-bit palettes (several per map, e.g. times of day), then 128x128 8bpp tiles (4-byte header + 16384 indices). A `.MAP` starts with a u32 offset table (setup, optional TIM images and objects, elements, collision); the setup holds camera, lights and the tile grid (`0xFFFFFFFF` = empty cell, other cells consume the TFS tiles in order). The elements hold 10 spawn points, the warp destinations and the Digimon count, followed by a 100x100 collision map. `psxrom_map_parse`, `psxrom_tfs_parse` and `psxrom_map_render` decode these; `map`/`map-all` print the details and write PNGs. Sprites: the `.MAP` embeds 8bpp and 4bpp TIMs, a list of objects (a texel rectangle, a CLUT selector: `0xFFFF` = the TFS palette, `< 16` = a 4bpp sub-palette, otherwise a VRAM CLUT row minus 468) and instances placing them at pixel positions on the background with up to 8 animation steps (negative ids hide it, `-1` ends the list). `psxrom_map_render_object` decodes one sprite and `psxrom_map_render_scene` composites the instances at a given frame; `map <path> <prefix>` writes the composited scene (frame 0) and every sprite as `<prefix>_obj<N>.png`. Not decoded: roaming Digimon records and map names (which live in the executable). Layout from [DW1ModelConverter](https://github.com/Operation-Decoded/DW1ModelConverter).
