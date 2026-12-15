#!/usr/bin/env python3
"""Local development server for the swmcu WebAssembly bundle.

Serves the bundle with the correct MIME types for .wasm/.data files and adds the
cross-origin isolation headers required for SharedArrayBuffer, which Qt's
multi-threaded WebAssembly builds need:

    Cross-Origin-Opener-Policy: same-origin
    Cross-Origin-Embedder-Policy: require-corp

Single-threaded Qt WebAssembly builds run without those headers, but sending
them is harmless. The headers apply to every response, so pages embedding
cross-origin resources would need `--no-isolation` (or their own server).

Usage:
    python3 serve.py                       # serve dist/swmcu-web on 127.0.0.1:8080
    python3 serve.py --port 9000
    python3 serve.py --directory /path/to/swmcu-web
    python3 serve.py --bind 0.0.0.0 --port 8080
    python3 serve.py --no-isolation
"""

from __future__ import annotations

import argparse
import functools
import http.server
import mimetypes
import os
import sys
from pathlib import Path

COOP_HEADER = "Cross-Origin-Opener-Policy"
COOP_VALUE = "same-origin"
COEP_HEADER = "Cross-Origin-Embedder-Policy"
COEP_VALUE = "require-corp"

EXTRA_MIME_TYPES = {
    ".wasm": "application/wasm",
    ".data": "application/octet-stream",
    ".js": "text/javascript; charset=utf-8",
    ".mjs": "text/javascript; charset=utf-8",
    ".json": "application/json; charset=utf-8",
    ".svg": "image/svg+xml",
    ".webmanifest": "application/manifest+json",
    ".html": "text/html; charset=utf-8",
    ".css": "text/css; charset=utf-8",
}


def guess_default_directory() -> Path:
    """Pick the bundle directory: alongside this script, or <repo>/dist/swmcu-web."""
    script_dir = Path(__file__).resolve().parent
    if (script_dir / "index.html").is_file():
        return script_dir
    repo_root = script_dir.parent.parent
    candidate = repo_root / "dist" / "swmcu-web"
    if (candidate / "index.html").is_file():
        return candidate
    return script_dir


class SwmcuHandler(http.server.SimpleHTTPRequestHandler):
    """Static file handler with WebAssembly MIME types and COOP/COEP headers."""

    isolation = True

    def end_headers(self) -> None:
        self.send_header("Cache-Control", "no-store, max-age=0")
        self.send_header("X-Content-Type-Options", "nosniff")
        if self.isolation:
            self.send_header(COOP_HEADER, COOP_VALUE)
            self.send_header(COEP_HEADER, COEP_VALUE)
        super().end_headers()

    def log_message(self, format: str, *args: object) -> None:  # noqa: A002
        sys.stderr.write("[web] %s - %s\n" % (self.address_string(), format % args))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Serve the swmcu WebAssembly bundle over HTTP with COOP/COEP headers."
    )
    parser.add_argument(
        "--directory",
        "-d",
        default=None,
        help="Bundle directory to serve (default: this script's directory or <repo>/dist/swmcu-web).",
    )
    parser.add_argument("--bind", "-a", default="127.0.0.1", help="Address to bind (default: 127.0.0.1).")
    parser.add_argument("--port", "-p", type=int, default=8080, help="Port to listen on (default: 8080).")
    parser.add_argument(
        "--no-isolation",
        action="store_true",
        help="Do not send COOP/COEP headers (required only for multi-threaded builds).",
    )
    args = parser.parse_args(argv)

    directory = Path(args.directory).expanduser().resolve() if args.directory else guess_default_directory()
    if not directory.is_dir():
        parser.error("bundle directory does not exist: %s" % directory)
    if not (directory / "index.html").is_file() and not (directory / "swmcu.html").is_file():
        sys.stderr.write(
            "[web] warning: %s does not contain index.html or swmcu.html; "
            "run scripts/package-web.sh first\n" % directory
        )

    mimetypes.init()
    for extension, mime_type in EXTRA_MIME_TYPES.items():
        mimetypes.add_type(mime_type.split(";", 1)[0], extension)
    # SimpleHTTPRequestHandler builds extensions_map at import time, so update
    # the handler's map explicitly for WebAssembly and modern web assets.
    extensions_map = dict(http.server.SimpleHTTPRequestHandler.extensions_map)
    for extension, mime_type in EXTRA_MIME_TYPES.items():
        extensions_map[extension] = mime_type.split(";", 1)[0]
    SwmcuHandler.extensions_map = extensions_map

    handler = functools.partial(SwmcuHandler, directory=str(directory))
    SwmcuHandler.isolation = not args.no_isolation

    try:
        server = http.server.ThreadingHTTPServer((args.bind, args.port), handler)
    except OSError as error:
        sys.stderr.write("[web] error: cannot bind %s:%s: %s\n" % (args.bind, args.port, error))
        return 1

    url_host = "localhost" if args.bind in ("127.0.0.1", "0.0.0.0", "::") else args.bind
    scheme = "http"
    print("[web] serving %s" % directory)
    print("[web] open %s://%s:%d/" % (scheme, url_host, args.port))
    if not args.no_isolation:
        print("[web] sending %s: %s and %s: %s" % (COOP_HEADER, COOP_VALUE, COEP_HEADER, COEP_VALUE))
    print("[web] press Ctrl+C to stop")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\n[web] stopped")
    finally:
        server.server_close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
