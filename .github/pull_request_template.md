## Summary

<!-- What does this change do, and why? Keep it short and concrete. -->

## Scope

<!-- Check the areas touched by this pull request. -->

- [ ] Application code (`src/`)
- [ ] QML UI (`qml/`)
- [ ] Simulator cores / firmware (`src/sim/`, `firmware/`, `examples/`)
- [ ] Translations (`i18n/`)
- [ ] Tests (`tests/`)
- [ ] Build system (`CMakeLists.txt`, `CMakePresets.json`, `cmake/`)
- [ ] Packaging (`packaging/`, `scripts/package-*`)
- [ ] CI workflows (`.github/workflows/`)
- [ ] Documentation (`docs/`, `README.md`)

## Validation

<!-- Check every item that was actually run, and note anything skipped. -->

- [ ] Configured and built: `cmake --preset desktop && cmake --build --preset desktop`
- [ ] Tests pass: `ctest --preset desktop`
- [ ] Build without 3D still works when relevant: `cmake --preset no-3d && cmake --build --preset no-3d`
- [ ] Packaging/CI changes: `python3 packaging/validate.py` and `bash -n scripts/package-*.sh`
- [ ] Workflow changes: `actionlint .github/workflows/*.yml`
- [ ] Manually exercised the changed UI or firmware scenario
- [ ] Not applicable (documentation-only change)

## Platforms tested

<!-- OS/architecture, Qt version and build type, for example:
     macOS 15 arm64, Qt 6.8.3, Release; Linux x86_64, Qt 6.8.3, Debug. -->

## Notes for reviewers

<!-- Known limitations, follow-up work, screenshots, or packaging/CI caveats. -->
