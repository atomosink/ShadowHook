# Changelog

All notable changes to this project are documented in this file.

## Release Notes

**v2.0.2**

- Added intercept at an arbitrary instruction position inside a symbol: `shadowhook_intercept_sym_addr_offset()` and `shadowhook_intercept_sym_offset()`, with instruction-boundary validation before hooking (new errno `46 - Invalid instruction offset in symbol`).
- Added `shadowhook_init_2()` with a `nothing_fd` parameter (the existing `shadowhook_init()` stays ABI-compatible and loads from disk), and `ConfigBuilder.setNothingFd()` in Java: load `libshadowhook_nothing.so` from a memfd via `android_dlopen_ext` instead of from disk.
- Hardened symbol-offset intercept: validates complete instructions, A32/Thumb mode, BLX and original code bytes; validates by-name offset 0 and preserves pending errno; closes the memfd nothing handle and propagates linker monitor availability.
- Fixed: ported xDL non-fragment NOTYPE suffix fallback in `xdl_dsym()` from upstream.
- Fixed: linker initialization failure is no longer fatal (improves compatibility with newer Android versions).
- Fixed: thread-safe initialization with `pthread_once`.
- Fixed: ported xDL pathname matching and IFUNC initialization race fixes from xDL dev.
- Added systest coverage for intercept-by-symbol-offset on arm64 and thumb.
- Added CI: GitHub Actions build workflow with manual dispatch.
