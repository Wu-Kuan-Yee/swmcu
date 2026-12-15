# WebAssembly (web) packaging

This directory contains the custom loading page and local development server for
the swmcu WebAssembly build.

## Files

| File | Purpose |
| --- | --- |
| `shell.html` | Custom loading page. Placeholders `@APPNAME@`, `@APPEXPORTNAME@` and `@PRELOAD@` are filled by `scripts/package-web.sh` from Qt's generated `swmcu.html`. |
| `serve.py` | Python 3 static server with WebAssembly MIME types and COOP/COEP headers. Also copied into `dist/swmcu-web/`. |
| `README.md` | This file. |

## Requirements

- Qt 6.8+ for WebAssembly kit (install the *WebAssembly (single-threaded)* or
  *WebAssembly (multi-threaded)* component, plus the `qtquick3d` and
  `qtshadertools` add-on modules when `SWMCU_ENABLE_3D=ON`).
- Emscripten SDK matching the Qt kit (`emsdk` 3.1.56 for Qt 6.8; the exact
  version is listed in Qt's WebAssembly documentation for each release).
- CMake 3.21+, Ninja (recommended), and Python 3 for the local server.
- The `SWMCU_ENABLE_3D=ON` build requires WebGL 2 (OpenGL ES 3.0) in the
  browser; Qt Quick 3D does not support WebGL 1.

Environment variables: `QT_WASM_PATH` (or `QT_ROOT_DIR`), `EMSDK`, optional
`QT_HOST_PATH`, `SWMCU_VERSION`, `SWMCU_BUILD_DIR` (default `build-wasm`),
`SWMCU_DIST_DIR`, `SWMCU_WEB_BUILD_TYPE` (default `Release`),
`SWMCU_ENABLE_3D`, `SWMCU_WEB_PORT`.

## Usage

```bash
export QT_WASM_PATH=/path/to/Qt/6.8.3/wasm_singlethread
export EMSDK=/path/to/emsdk
scripts/package-web.sh
scripts/package-web.sh --serve        # package, then start the local server
```

Outputs:

| Path | Description |
| --- | --- |
| `dist/swmcu-web/index.html` | Custom loading page (swmcu branding, progress and error UI). |
| `dist/swmcu-web/swmcu.html` | Qt-generated default loading page (kept as a fallback). |
| `dist/swmcu-web/swmcu.js` | Emscripten JavaScript runtime. |
| `dist/swmcu-web/swmcu.wasm` | Statically linked application + Qt runtime. |
| `dist/swmcu-web/qtloader.js` | Qt loader API (Qt 6.6+ style `qtLoad`). |
| `dist/swmcu-web/serve.py` | Local server with COOP/COEP headers. |
| `dist/swmcu-web/favicon.png` | App icon, when `resources/icons/swmcu-512.png` exists. |
| `dist/swmcu-web/README.txt` | Deployment notes shipped with the bundle. |
| `dist/swmcu-<version>-web.zip` | Zip of `swmcu-web/` for upload (when `zip` or `python3` is available). |

## Serving and COOP/COEP

A web server is required; opening `index.html` via `file://` does not work.
`serve.py` prints the URL (default `http://localhost:8080/`) and sends:

```text
Cross-Origin-Opener-Policy: same-origin
Cross-Origin-Embedder-Policy: require-corp
```

These headers create a cross-origin isolated context, which is required for
`SharedArrayBuffer` when using Qt's **multi-threaded** WebAssembly kit. The
single-threaded kit works without them, and sending them is harmless unless the
page embeds cross-origin resources (use `--no-isolation` to disable them).
`http://localhost` is treated as a secure context by browsers, so no TLS
certificate is needed for local testing; production deployments should use
HTTPS.

```bash
python3 dist/swmcu-web/serve.py                  # serves dist/swmcu-web
python3 dist/swmcu-web/serve.py --port 9000
python3 dist/swmcu-web/serve.py --bind 0.0.0.0   # expose to a LAN/device
python3 dist/swmcu-web/serve.py --no-isolation
```

`emrun` from Emscripten or `python3 -m http.server` also work for
single-threaded builds, but plain `http.server` does not send the COOP/COEP
headers needed by multi-threaded builds.

## Browser support and limitations

- Tested browsers for Qt for WebAssembly: current Chrome, Edge, Firefox and
  Safari on desktop; mobile Safari and Android Chrome also work.
- WebGL is required even for non-3D applications because Qt's WebAssembly
  platform uses WebGL; WebGL 2 is additionally required for the 3D scene
  (`SWMCU_ENABLE_3D=ON`).
- File import: Qt's file dialog on the web uses an HTML `<input type="file">`
  picker. Imported files are read into the browser's in-memory filesystem;
  they are not written back to the user's disk. Only user-selected files are
  accessible — there is no direct filesystem access. Persistent storage across
  reloads requires IndexedDB (Emscripten IDBFS) support in the application.
- Fonts: system fonts are not available in the sandbox; fonts must be shipped
  with the application (Qt for WebAssembly embeds a fallback font). Bundle any
  custom UI fonts through Qt resources.
- Threading: the default single-threaded build avoids `SharedArrayBuffer`
  requirements, which is the most compatible deployment. The multi-threaded
  build requires cross-origin isolation and the browser's
  `SharedArrayBuffer` support, and has extra limitations (no Qt Quick threaded
  render loop, blocking the main thread is not allowed).
- Networking inside the sandbox is limited to same-origin/CORS HTTP(S) and
  WebSocket; raw TCP/UDP sockets are not available.
- Debug builds produce very large `.wasm` files. Use `Release` (or
  `RelWithDebInfo`) builds for deployment and serve `.wasm` with gzip or brotli
  compression.
- Native styles (Windows/macOS) are not available; the app is responsible for
  its own cross-platform look (Qt Quick Controls styles work).

## Verification status

- Locally validated: `serve.py` compiles (`python3 -m py_compile`) and was run
  locally to confirm `.wasm` is served as `application/wasm` with
  `Cross-Origin-Opener-Policy: same-origin` and
  `Cross-Origin-Embedder-Policy: require-corp`; `shell.html` is checked as HTML
  and its inline script is checked for JavaScript syntax with Node when
  available; `package-web.sh` passes `bash -n`; `serve.py`'s COOP/COEP/MIME
  behavior is verified against a local HTTP request.
- Not validated in this environment: a real WebAssembly build and browser run
  (no Qt for WebAssembly kit or emsdk is installed here). CI's `web.yml` /
  `release.yml` jobs build the bundle with Qt 6.8.3 for WebAssembly and
  Emscripten 3.1.56; see `docs/PACKAGING.md`.
