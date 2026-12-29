# stb_vorbis, stb_image_write and stb_image

`stb_vorbis.c` by Sean Barrett and contributors, from https://github.com/nothings/stb at commit 2c980bb59875b0d32144a71867fbdebb2f77cd20,
unchanged, under its choice of the MIT licence or the Unlicense (public domain), as the file says at its end. Noktus decodes the custom
soundtrack's Ogg Vorbis recordings with it (`src/audio/decode.cpp`).

`stb_image_write.h` (v1.16), from the same commit, unchanged, under the same choice of licences. `noktus-convert export-png` writes PNGs with
it (`convert/png.cpp`).

`stb_image.h` (v2.34), from https://github.com/nothings/stb at commit 21866938dc8288aec83f31bb02e655a0d3847cd7, unchanged, under the same choice of licences.
`noktus-convert compress-pack` reads pack pictures' PNGs with it (`convert/compress_pack.cpp`).
