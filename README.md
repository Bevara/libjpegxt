# libjpegxt
This filter decodes JPEG XT (ISO/IEC 18477) images, with their HDR, lossless and opacity layers, and the JPEG processes beyond baseline (12 bits, lossless, hierarchical), using libjpeg-xt.

A JPEG XT file is first an ordinary JPEG: any JPEG decoder shows its base layer. This filter also reads what the extension layers add, and gives the picture as 8-bit RGB:
- more than 8 bits (up to 16, part 6) are brought back to 8;
- an HDR picture (part 7, profiles A, B, C and D) is shown at exposure 0: linear values above 1 are clipped, then the sRGB curve is applied;
- lossless coding (part 8) gives the source back exactly, before the reduction to 8 bits;
- an opacity (part 9) is applied on white.

It reads ordinary JPEG files too, baseline and progressive, in grey or in colour, as well as the 12-bit, lossless and hierarchical processes of the original JPEG standard, which most decoders refuse. Pictures in CMYK, or with more than three components, are refused.

It is licensed as a whole under the GNU General Public License, version 3 or later, as libjpeg-xt is: see [LICENCE](LICENCE).

## JPEG streams from a demultiplexer

Besides whole files, the filter takes a JPEG stream (`GF_CODECID_JPEG`, one
picture per packet), which is what the `dicom` filter sends for the JPEG
transfer syntaxes - baseline, 12-bit extended and lossless. The properties
of the source are kept. When it declares the pixel format
`GF_4CC('G','R','1','6')` (16-bit grey, little endian), grey pictures leave
in that format with all their bits, for the `greywin` filter to window.

## Requirements

[CMake](https://cmake.org/) is used as a build system. To install it, follow
[Debian build instructions](developing_in_debian.md).

[Emscripten SDK](https://emscripten.org/) is required for building
WebAssembly artifacts. To install it, follow the
[Download and Install](https://emscripten.org/docs/getting_started/downloads.html)
guide:

```bash
cd $OPT

# Get the emsdk repo.
git clone https://github.com/emscripten-core/emsdk.git

# Enter that directory.
cd emsdk

# Download and install the latest SDK tools.
./emsdk install latest

# Make the "latest" SDK "active" for the current user. (writes ~/.emscripten file)
./emsdk activate latest
```

## Building the accessor

```bash
# Setup EMSDK and other environment variables. In practice EMSDK is set to be
# $OPT/emsdk.
source $OPT/emsdk/emsdk_env.sh

# Assuming you are in the root level of the cloned repo :
emcmake cmake .
emmake make
```

Once built, you can use and distribute libjpegxt_1.wasm with your universal tags.

## Documentation

For more details, please visit our documentation at https://bevara.com/documentation/develop/.
