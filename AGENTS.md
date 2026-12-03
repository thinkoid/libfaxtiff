# libfaxtiff

Dependency-free C library for CCITT Group 3 (1D/2D) and Group 4 fax
compression, carved from libtiff behind a buffer-in / buffer-out API
(`<libfaxtiff/libfaxtiff.h>`).

## Invariants

- **Raster format**: 1bpp packed MSB-first, `1` = black, `0` = white,
  `ceil(columns / 8)` bytes per row, no inter-row padding.
- **Parameter guards**: `validate_params` enforces G4 with `end_of_block = 1`
  and G3-2D (`k > 0`) with `end_of_line = 1` (the per-row 1D/2D tag bit rides
  on EOL). Do not weaken these checks.
- **Byte-type convention**: `char*` is canonical for byte storage/transport;
  `unsigned char` appears only at bit/byte-arithmetic sites via explicit local
  casts; no `uint8_t`.
- Preserve upstream libtiff copyright notices in `fax3.c`, `fax3.h`,
  `fax3sm.c`, and `t4.h`.

## Building and testing

```sh
meson setup build
meson compile -C build
meson test -C build
```

- Verify codec changes with `utils/cfc` -> `utils/cfd` round-trips across G4,
  G3-1D, and G3-2D, and cross-decode against an independent CCITT codec
  (remember opposite photometric polarity and masking trailing row-padding
  bits when `columns % 8 != 0`).
- Public repo: no personal names or hostnames. Work on `master`; commit only on
  explicit instruction.
