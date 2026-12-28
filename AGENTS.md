# Quindle

A fork of [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader) for one device, the Xteink X4 Pro (ESP32-S3, 8 MB PSRAM, 480×800 e-ink, touch). `src/` and `lib/` stay close to upstream so its fixes can still be merged. The code for other boards is not built or tested here.

Check changes with `python3 scripts/check.py`. [README.md](README.md) lists the steps.

## Rules

- Never write a bootloader or partition table to a reader. Ask before any write to a reader or its card.
- Ask before pushing. Do not open pull requests.
- Every word on screen must earn its place. The same goes for docs and comments.
- Commits are `<type>: <summary>`, at most 50 characters, with no assistant trailers.
- Format C++ with `uv tool run clang-format==21.1.8 -i FILE`.

## Easy to get wrong

- **Storage:** use `Storage` and `HalFile`, never SdFat or the SDK directly. They hold the lock that keeps two tasks off the card.
- **Memory:** there are no exceptions, so a failed `new` aborts. Use `makeUniqueNoThrow` and check it. Internal RAM is scarce; large buffers go in PSRAM.
- **Input:** `MappedInputManager` updates once per frame. A second update loses presses. A screen opened on a press must ignore that press's release.
- **Rendering:** one task draws. Never call `requestUpdateAndWait()` while holding `RenderLock`.
- **Layout:** take sizes from the renderer and theme. All four orientations must work.
- **Text:** on-screen strings live in `lib/I18n/translations/english.yaml` and are used as `tr(STR_NAME)`.
- **Generated files:** edit `src/network/html/`, the translations and `apps/*-body.lua`, not their output.
- **Book caches:** bump `BOOK_CACHE_VERSION` or `SECTION_FILE_VERSION` when saved layout changes, and update [file-formats.md](docs/file-formats.md).
- **SDK:** `freeink-sdk` is a pinned submodule. Change the firmware, not the submodule.
- **XML:** keep `XML_GE=0`. Books are untrusted.
