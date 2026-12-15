# Contributing to swmcu

Thanks for helping make swmcu better! This guide covers the development
workflow, coding conventions, commit style and what to check before opening a
pull request.

## Ways to contribute

- **Firmware demos and boards:** add a new starter lab, a new MCU board, or
  improve an existing demo's behaviour and documentation.
- **Parts and devices:** add a component with pins, properties, a 3D body and a
  behavioural model.
- **Simulation:** improve CPU coverage, add peripherals or a new core, extend
  the electrical solver and tests.
- **Interface:** refine the 3D/2D workbench, pages, responsiveness, input
  handling and accessibility.
- **Translations:** improve the 32 catalogs or add a new language.
- **Packaging and docs:** test builds on your platform, improve packaging
  scripts, CI or documentation.

## Getting started

1. Read [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the layer map and
   [docs/BUILDING.md](docs/BUILDING.md) for prerequisites.
2. Build and run the tests:

   ```bash
   cmake --preset desktop
   cmake --build --preset desktop
   ctest --preset desktop
   ./build/desktop/swmcu
   ```

   If you do not have the `desktop` preset toolchain, use plain CMake as shown in
   [README.md](README.md). To work on the 2D fallback or low-end targets, add
   `-DSWMCU_ENABLE_3D=OFF`.
3. Create a topic branch, make focused changes, and run the relevant tests.
4. Open a pull request using the template; describe what changed, how it was
   tested, and any platform-specific notes.

## Coding conventions

- **Language:** C++20, QML (Qt 6.8+), CMake, Python 3 for tooling. Keep source
  files, comments, identifiers, tests, docs and commit messages in English.
- **Formatting:** four spaces for C++/QML/CMake, two spaces for JSON; LF line
  endings; final newline; no trailing whitespace. Follow the existing style.
  `.editorconfig` and `.gitattributes` encode this.
- **C++:** keep simulation/model code free of GUI dependencies; prefer value
  types, `QString`/`QVector`/`QVariantMap` at the controller boundary, and plain
  structs inside the simulator. Never throw from simulation code — report errors
  through return values, error keys or clean faults. No target-specific
  intrinsics or platform `#ifdef`s except where a Qt feature genuinely differs.
- **QML:** keep pages responsive and test at 1440×900 and 430×900 logical
  pixels. Use the design tokens in `Theme.colors` and the shared components in
  `qml/components/` rather than hardcoded colors. New user-visible strings must
  use `qsTr("key")` with a matching entry in `i18n/en.json` and all catalogs.
- **Simulation:** document register maps and exact behaviour for new
  peripherals in [docs/FIRMWARE.md](docs/FIRMWARE.md). Add focused tests for
  new instructions, register behaviour and electrical rules.
- **Firmware demos:** include sources, a reproducible build script, the built
  Intel HEX image, a README (wiring, registers, behaviour, limitations) and
  validation. Do not commit build directories or host-specific paths.
- **Git hygiene:** keep `.gitignore`, `.gitattributes` and `.editorconfig`
  cross-platform. Never commit build output, SDK files, signed credentials,
  local paths, machine names or user-specific configuration.

## Commit messages

Use clear, concise English in the conventional form:

```
feat: add 7-segment display part and model
fix: correct AVR AREF pin mapping
test: cover UF2 block validation
docs: describe firmware register maps
build: add Android packaging script
```

- Use the imperative mood (“add”, not “added”); keep the subject ≤ 72
  characters; explain the *why* in the body when it is not obvious.
- Reference issues or discussions when relevant.
- Keep commits focused so history is easy to review and bisect. Do not mix
  unrelated formatting or refactors with functional changes.

## Tests and checks

Before opening a pull request:

```bash
ctest --test-dir build --output-on-failure       # all C++ tests
python3 packaging/validate.py                    # packaging/CI metadata checks
```

- New CPU instructions or peripherals: extend `tests/test_*_cpu.cpp` or
  `tests/test_integration.cpp`.
- Firmware parsing changes: extend `tests/test_firmware.cpp`.
- Catalog or localization changes: run `test_catalog_i18n` and ensure all 32
  catalogs still match key-for-key and placeholder-for-placeholder.
- UI changes: include screenshots (dark/light and, for responsive work, a phone
  width) in the pull request description.
- Packaging changes: run `packaging/validate.py`, syntax-check shell scripts
  (`bash -n`), and describe which target SDK you used.

## Adding a new language

See [docs/I18N.md](docs/I18N.md). In short: copy `en.json` to `<code>.json`,
translate, add the language to `i18n/languages.json`, rebuild and run
`test_catalog_i18n`. Keep key order and placeholders identical to English.

## Reporting bugs

Use the issue templates. A useful bug report includes:

- swmcu version, OS, architecture and how you built it (Qt version, 3D on/off);
- steps to reproduce and what you expected;
- the project file (or a minimal circuit), firmware file/format and serial
  output if relevant;
- logs or screenshots.

For simulation bugs, attach the offending `.hex`/`.bin`/`.elf`/`.uf2` or project
window if you can share it, and note the exact board and firmware id.

## License

By contributing, you agree that your contributions are licensed under the
project's [MIT License](LICENSE). Third-party assets must be compatible with
that license and must include their license text and attribution.
