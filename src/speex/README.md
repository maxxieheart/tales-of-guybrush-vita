# Speex 1.2.1 (decoder library), vendored

The iPad voice files (`.vox`, VoiceData) are Speex packets; the original links libspeex
statically (`_speex_decoder_init`, `_speex_decode_int` in MonkeyIsland101).

- Source: `speex-1.2.1.tar.gz` from https://downloads.xiph.org/releases/speex/ (downloaded
  2026-12-09 with permission), SHA-256
  `4b44d4f2b38a370a2d98a78329fefc56a0cf93d1c1be70029217baae6628feea`, matching the published
  `SHA256SUMS.txt`.
- Copied unchanged: the `libspeex_la_SOURCES` files of `libspeex/Makefile.am` (without the
  optional Vorbis psycho-acoustics and FFT sources), the library's headers, `include/speex/*.h`.
- Written here (marked `TOMI:`): `libspeex/config.h` (configure is not run: floating point,
  C99 variable-length arrays) and `include/speex/speex_config_types.h` (from the `.in`).
- Licence: BSD (see `COPYING`).
