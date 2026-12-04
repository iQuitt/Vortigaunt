# studiomdl (Vortigaunt build)

This is the `studiomdl` model compiler from the Half-Life 1 SDK, modified for Vortigaunt.

- Source: https://github.com/ValveSoftware/halflife, commit `b1b5cf5892918535619b2937bb927e46cb097ba1`
  (`utils/studiomdl`, `utils/common` and the headers it includes).
- Modified by the Vortigaunt project starting on 2026-12-04. The changes are listed below.
- License: the Half-Life 1 SDK license in [LICENSE](LICENSE). It is shipped next to the program as
  `studiomdl_LICENSE.txt`. This program is built and shipped on its own. It is not linked into Vortigaunt.
- `stb/stb_image.h` is stb_image 2.29 by Sean Barrett (public domain or MIT, see the end of the file).

## Changes from the SDK

- **64-bit builds:** `write.c` no longer cuts pointers to `int` when it aligns the output.
- **Error messages:** errors and warnings are printed as `file(line): error: text`, with the QC or SMD line they come from
  and how to fix them. Errors found after reading, such as an unknown bone in `$attachment`, point to the QC line that
  named it. The `************ ERROR ************` banner is still printed for tools that look for it.
- **Textures:** 24-bit and 32-bit BMP, PNG, TGA and JPEG are read and reduced to 256 colors (median cut). A picture
  with see-through pixels is drawn masked. Those pixels use palette index 255. A picture too big for a studio texture
  (640×480 bytes) is halved until it fits.
- **Texture size:** the whole picture is kept and UVs map to `u × width`, `(1 − v) × height`. This is what later
  studiomdl builds do, and a model decompiled by Vortigaunt compiles back with the same texels. UVs outside 0–1 and
  chrome textures are kept as they are. An 8-bit BMP over 640×480 bytes is kept at its size with a warning. `-crop`
  brings back the SDK behavior of cutting the texture to the UVs.
- **Limits:** a `$body` SMD over 2048 vertices, 2048 normals or 20000 triangles is split into extra body parts
  (`name_2`, `name_3`, …). A `$bodygroup` choice cannot be split and gives an error. More than four attachments gives a
  warning, because the game keeps four per entity. At the end the compiler prints how much of each `studio.h` limit the
  model uses.
- **Bones:** a bone with no vertices is kept when an `$attachment` or `$bonecontroller` is on it.
- **`$texrendermode`:** `fullbright` and `flatshade` are accepted as well as `additive` and `masked`, in any case.
- **Source SMDs:** a triangle corner with bone weights (`… u v links bone weight …`) is put on its heaviest bone.
- **Smaller fixes:**
  - `$body "name.smd"` works as well as `$body "name"`.
  - A QC without `$cd` reads files from its own folder.
  - `end` lines with trailing spaces are accepted.
  - SMD names longer than 63 characters are opened in full.
  - Each body part can hold 32 submodels, instead of 32 for the whole model.
  - Bone, frame, texture, controller, submodel and body part counts are checked before they are written.

The command line and QC commands are the same as the SDK's, so the program can replace another GoldSrc studiomdl.
