#!/usr/bin/env python3
"""Validate the packaging scaffolding, CI workflows and documentation assets.

Checks performed:
  * shell syntax (bash -n) for scripts/package-*.sh and packaging/common/common.sh
  * PowerShell syntax via pwsh's parser when pwsh is available
  * YAML syntax for .github/workflows/*.yml and packaging/linux/flatpak/*.yml
  * XML well-formedness for plist, manifest, AppStream, storyboard and vector files
  * plutil -lint for Apple plist files when plutil is available
  * JSON syntax and JSON5 syntax (comments, single quotes, trailing commas)
  * structural checks for the Android, iOS, HarmonyOS, Web and CPack layouts
  * repository hygiene: no host-specific paths, user names or tooling references

This script has no third-party Python dependencies. YAML parsing uses PyYAML when
available, otherwise falls back to Ruby's YAML, and finally to a syntax-only
check. Run from anywhere:

    python3 packaging/validate.py
"""

from __future__ import annotations

import importlib.util
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
PACKAGING_DIR = REPO_ROOT / "packaging"
SCRIPTS_DIR = REPO_ROOT / "scripts"
WORKFLOWS_DIR = REPO_ROOT / ".github" / "workflows"
DOCS_DIR = REPO_ROOT / "docs"

FORBIDDEN_PATTERNS = [
    (re.compile(r"/Users/[A-Za-z0-9._-]+"), "host-specific user path"),
    (re.compile(r"/home/[A-Za-z0-9._-]+"), "host-specific user path"),
    (re.compile(r"C:\\\\?Users\\\\?", re.IGNORECASE), "host-specific user path"),
    (re.compile(r"/opt/homebrew"), "host-specific Homebrew path"),
    (re.compile(r"(?<![A-Za-z0-9_-])/Applications/"), "host-specific application path"),
    (re.compile(r"\bgywu\b"), "local user name"),
    (
        re.compile(
            r"\b(AI|LLM|GPT|ChatGPT|Claude|Copilot|Gemini|DeepSeek|assistant)\b",
            re.IGNORECASE,
        ),
        "AI/tooling mention",
    ),
]

TEXT_SUFFIXES = {
    ".sh",
    ".ps1",
    ".py",
    ".yml",
    ".yaml",
    ".xml",
    ".plist",
    ".in",
    ".json",
    ".json5",
    ".md",
    ".txt",
    ".cmake",
    ".desktop",
    ".nsi",
    ".ets",
    ".ts",
    ".cpp",
    ".h",
    ".html",
    ".js",
    ".css",
}
TEXT_NAMES = {"Makefile", "LICENSE", "common.sh", "serve.py"}

results: list[tuple[bool, str, str]] = []


def record(ok: bool, name: str, detail: str = "") -> None:
    results.append((ok, name, detail))
    status = "PASS" if ok else "FAIL"
    line = "[%s] %s" % (status, name)
    if detail:
        line += " -- " + detail
    print(line)


def run_command(args: list[str], cwd: Path | None = None) -> tuple[int, str]:
    try:
        completed = subprocess.run(
            args,
            cwd=str(cwd) if cwd else None,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=120,
        )
        return completed.returncode, completed.stdout.strip()
    except FileNotFoundError:
        return 127, "command not found: %s" % args[0]
    except subprocess.TimeoutExpired:
        return 124, "timeout: %s" % " ".join(args)


# ---------------------------------------------------------------------------
# JSON5 support (comments, single-quoted strings, trailing commas)
# ---------------------------------------------------------------------------
def strip_json5(text: str) -> str:
    """Convert a JSON5 document to JSON accepted by json.loads."""
    output: list[str] = []
    index = 0
    length = len(text)
    while index < length:
        char = text[index]
        # Comments.
        if char == "/" and index + 1 < length:
            nxt = text[index + 1]
            if nxt == "/":
                index += 2
                while index < length and text[index] not in "\r\n":
                    index += 1
                continue
            if nxt == "*":
                index += 2
                while index + 1 < length and not (text[index] == "*" and text[index + 1] == "/"):
                    index += 1
                index += 2
                continue
        # Strings.
        if char in ("'", '"'):
            quote = char
            index += 1
            buffer: list[str] = []
            while index < length and text[index] != quote:
                if text[index] == "\\" and index + 1 < length:
                    escape = text[index + 1]
                    if escape == "'":
                        buffer.append("'")
                    elif escape == '"':
                        buffer.append('"')
                    elif escape in ("\\", "/", "b", "f", "n", "r", "t"):
                        buffer.append("\\" + escape)
                    elif escape == "u" and index + 5 < length:
                        buffer.append(text[index : index + 6])
                        index += 6
                        continue
                    elif escape == "\n":
                        pass
                    else:
                        buffer.append(escape)
                    index += 2
                    continue
                buffer.append(text[index])
                index += 1
            index += 1  # closing quote
            output.append(json.dumps("".join(buffer)))
            continue
        output.append(char)
        index += 1
    cleaned = "".join(output)
    # Remove trailing commas before } or ].
    previous = None
    while previous != cleaned:
        previous = cleaned
        cleaned = re.sub(r",(\s*[}\]])", r"\1", cleaned)
    return cleaned


def check_json(path: Path) -> None:
    try:
        json.loads(path.read_text(encoding="utf-8"))
        record(True, "json: %s" % path.relative_to(REPO_ROOT), "")
    except Exception as error:  # noqa: BLE001
        record(False, "json: %s" % path.relative_to(REPO_ROOT), str(error))


def check_json5(path: Path) -> None:
    try:
        json.loads(strip_json5(path.read_text(encoding="utf-8")))
        record(True, "json5: %s" % path.relative_to(REPO_ROOT), "")
    except Exception as error:  # noqa: BLE001
        record(False, "json5: %s" % path.relative_to(REPO_ROOT), str(error))


# ---------------------------------------------------------------------------
# YAML validation
# ---------------------------------------------------------------------------
def validate_yaml(path: Path) -> None:
    text = path.read_text(encoding="utf-8")
    rel = path.relative_to(REPO_ROOT)
    if importlib.util.find_spec("yaml") is not None:
        import yaml  # type: ignore

        try:
            list(yaml.safe_load_all(text))
            record(True, "yaml: %s" % rel, "PyYAML")
        except Exception as error:  # noqa: BLE001
            record(False, "yaml: %s" % rel, str(error))
        return
    if shutil.which("ruby"):
        code, output = run_command(
            ["ruby", "-ryaml", "-e", "YAML.load_stream(File.read(ARGV[0]))", str(path)]
        )
        record(code == 0, "yaml: %s" % rel, "Ruby YAML" if code == 0 else output[:200])
        return
    # Syntax-only fallback: tabs are forbidden in YAML indentation and every
    # non-empty, non-comment line must be indented by spaces.
    bad_lines = [
        number
        for number, line in enumerate(text.splitlines(), start=1)
        if line.startswith("\t")
    ]
    if bad_lines:
        record(False, "yaml: %s" % rel, "tab indentation on lines %s" % bad_lines[:5])
    else:
        record(True, "yaml: %s" % rel, "fallback syntax check (no YAML parser installed)")


# ---------------------------------------------------------------------------
# XML validation
# ---------------------------------------------------------------------------
def validate_xml(path: Path) -> None:
    import xml.etree.ElementTree as element_tree

    rel = path.relative_to(REPO_ROOT)
    try:
        element_tree.parse(str(path))
        record(True, "xml: %s" % rel, "")
    except Exception as error:  # noqa: BLE001
        record(False, "xml: %s" % rel, str(error))


def validate_plist(path: Path) -> None:
    import xml.etree.ElementTree as element_tree

    rel = path.relative_to(REPO_ROOT)
    try:
        element_tree.parse(str(path))
    except Exception as error:  # noqa: BLE001
        record(False, "plist: %s" % rel, str(error))
        return
    if shutil.which("plutil"):
        code, output = run_command(["plutil", "-lint", str(path)])
        record(code == 0, "plist: %s" % rel, "plutil -lint" if code == 0 else output[:200])
    else:
        record(True, "plist: %s" % rel, "XML well-formed (plutil not installed)")


# ---------------------------------------------------------------------------
# Shell / PowerShell syntax
# ---------------------------------------------------------------------------
def check_shell_scripts() -> None:
    scripts = sorted(SCRIPTS_DIR.glob("package-*.sh")) + sorted(PACKAGING_DIR.glob("**/*.sh"))
    if not scripts:
        record(False, "shell scripts", "no packaging shell scripts found")
        return
    for script in scripts:
        code, output = run_command(["bash", "-n", str(script)])
        record(
            code == 0,
            "bash -n: %s" % script.relative_to(REPO_ROOT),
            "" if code == 0 else output[:300],
        )


def check_powershell() -> None:
    ps1 = SCRIPTS_DIR / "package-windows.ps1"
    if not ps1.is_file():
        record(False, "PowerShell script", "scripts/package-windows.ps1 missing")
        return
    pwsh = shutil.which("pwsh") or shutil.which("powershell")
    if not pwsh:
        record(True, "powershell parse: scripts/package-windows.ps1", "skipped (pwsh not installed)")
        return
    command = (
        "$errors = $null; $tokens = $null; "
        "[System.Management.Automation.Language.Parser]::ParseFile("
        "'%s', [ref]$tokens, [ref]$errors) | Out-Null; "
        "if ($errors -and $errors.Count -gt 0) { $errors | ForEach-Object { $_.Message }; exit 1 }"
        % str(ps1).replace("'", "''")
    )
    code, output = run_command([pwsh, "-NoProfile", "-Command", command])
    record(
        code == 0,
        "powershell parse: scripts/package-windows.ps1",
        "" if code == 0 else output[:300],
    )


# ---------------------------------------------------------------------------
# Structural checks
# ---------------------------------------------------------------------------
def check_android() -> None:
    manifest = PACKAGING_DIR / "android" / "AndroidManifest.xml"
    if not manifest.is_file():
        record(False, "android: manifest", "missing packaging/android/AndroidManifest.xml")
        return
    text = manifest.read_text(encoding="utf-8")
    checks = {
        'package="org.qtproject.example" placeholder': 'package="org.qtproject.example"' in text,
        "version placeholders": '-- %%INSERT_VERSION_CODE%% --' in text and '-- %%INSERT_VERSION_NAME%% --' in text,
        "app lib name placeholder": '-- %%INSERT_APP_LIB_NAME%% --' in text,
        "permission sentinel": "<!-- %%INSERT_PERMISSIONS -->" in text,
        "feature sentinel": "<!-- %%INSERT_FEATURES -->" in text,
        "QtActivity class": "org.qtproject.qt.android.bindings.QtActivity" in text,
        "FileProvider": "androidx.core.content.FileProvider" in text,
        "adaptive icon reference": "@mipmap/ic_launcher" in text,
        "app label reference": "@string/app_name" in text,
        "no broad storage permission": "READ_EXTERNAL_STORAGE" not in text
        and "WRITE_EXTERNAL_STORAGE" not in text
        and "MANAGE_EXTERNAL_STORAGE" not in text,
    }
    for name, ok in checks.items():
        record(ok, "android: %s" % name, "")
    icon = PACKAGING_DIR / "android" / "res" / "mipmap-anydpi-v26" / "ic_launcher.xml"
    record(icon.is_file(), "android: adaptive icon resource exists", str(icon.relative_to(REPO_ROOT)))
    strings = PACKAGING_DIR / "android" / "res" / "values" / "strings.xml"
    if strings.is_file():
        record(
            "%%INSERT_APP_NAME%%" in strings.read_text(encoding="utf-8"),
            "android: strings.xml app_name placeholder",
            "",
        )
    for required in (
        "packaging/android/README.md",
        "scripts/package-android.sh",
    ):
        record((REPO_ROOT / required).is_file(), "android: %s exists" % required, "")


def check_ios() -> None:
    plist = PACKAGING_DIR / "ios" / "Info.plist.in"
    if plist.is_file():
        text = plist.read_text(encoding="utf-8")
        checks = {
            "UILaunchStoryboardName LaunchScreen": "<string>LaunchScreen</string>" in text,
            "document types": "CFBundleDocumentTypes" in text,
            "swmcu firmware UTI": "org.swmcu.firmware" in text,
            "hex UTI": "org.swmcu.intelhex" in text,
            "bin UTI": "org.swmcu.firmware-bin" in text,
            "file sharing": "UIFileSharingEnabled" in text,
            "iPad orientations": "UISupportedInterfaceOrientations~ipad" in text,
            "bundle id": "org.swmcu.swmcu" in text,
        }
        for name, ok in checks.items():
            record(ok, "ios: %s" % name, "")
    else:
        record(False, "ios: Info.plist.in exists", "")
    storyboard = PACKAGING_DIR / "ios" / "LaunchScreen.storyboard"
    record(storyboard.is_file(), "ios: LaunchScreen.storyboard exists", "")
    appicon = PACKAGING_DIR / "ios" / "Assets.xcassets" / "AppIcon.appiconset" / "Contents.json"
    if appicon.is_file():
        try:
            data = json.loads(appicon.read_text(encoding="utf-8"))
            filenames = [image.get("filename") for image in data.get("images", [])]
            record(
                filenames == ["AppIcon-1024.png"],
                "ios: AppIcon.appiconset expects single 1024 icon",
                ", ".join(str(name) for name in filenames),
            )
        except Exception as error:  # noqa: BLE001
            record(False, "ios: AppIcon.appiconset JSON", str(error))
    else:
        record(False, "ios: AppIcon.appiconset/Contents.json exists", "")
    appicon_png = PACKAGING_DIR / "ios" / "Assets.xcassets" / "AppIcon.appiconset" / "AppIcon-1024.png"
    record(appicon_png.is_file(), "ios: AppIcon-1024.png exists", str(appicon_png.relative_to(REPO_ROOT)))
    for required in (
        "packaging/ios/README.md",
        "packaging/ios/ExportOptions.plist.in",
        "scripts/package-ios.sh",
    ):
        record((REPO_ROOT / required).is_file(), "ios: %s exists" % required, "")


def check_macos() -> None:
    plist = PACKAGING_DIR / "macos" / "Info.plist.in"
    if plist.is_file():
        text = plist.read_text(encoding="utf-8")
        checks = {
            "bundle id": "org.swmcu.swmcu" in text,
            "executable variable": "${MACOSX_BUNDLE_EXECUTABLE_NAME}" in text,
            "project version variable": "${PROJECT_VERSION}" in text,
            "icon file": "swmcu.icns" in text,
            "document types": "CFBundleDocumentTypes" in text,
            "minimum system version": "LSMinimumSystemVersion" in text,
        }
        for name, ok in checks.items():
            record(ok, "macos: %s" % name, "")
    else:
        record(False, "macos: Info.plist.in exists", "")
    for required in (
        "packaging/macos/swmcu.entitlements",
        "packaging/macos/README.md",
        "scripts/package-macos.sh",
    ):
        record((REPO_ROOT / required).is_file(), "macos: %s exists" % required, "")


def check_windows() -> None:
    nsi = PACKAGING_DIR / "windows" / "swmcu.nsi"
    if nsi.is_file():
        text = nsi.read_text(encoding="utf-8")
        checks = {
            "STAGE_DIR define check": "!ifndef STAGE_DIR" in text,
            "Unicode": "Unicode true" in text,
            "MUI2": "MUI2.nsh" in text,
            "uninstaller": "WriteUninstaller" in text,
            "per-user install": 'RequestExecutionLevel user' in text,
            "uninstall registry key": "Uninstall\\swmcu" in text,
        }
        for name, ok in checks.items():
            record(ok, "windows: %s" % name, "")
    else:
        record(False, "windows: swmcu.nsi exists", "")
    for required in (
        "packaging/windows/README.md",
        "scripts/package-windows.ps1",
    ):
        record((REPO_ROOT / required).is_file(), "windows: %s exists" % required, "")


def check_linux() -> None:
    desktop = PACKAGING_DIR / "linux" / "swmcu.desktop"
    if desktop.is_file():
        text = desktop.read_text(encoding="utf-8")
        checks = {
            "Desktop Entry header": "[Desktop Entry]" in text,
            "Exec=swmcu": "Exec=swmcu" in text,
            "Icon=org.swmcu.swmcu": "Icon=org.swmcu.swmcu" in text,
            "Categories": "Categories=" in text,
        }
        for name, ok in checks.items():
            record(ok, "linux: desktop %s" % name, "")
    metainfo = PACKAGING_DIR / "linux" / "org.swmcu.swmcu.metainfo.xml"
    if metainfo.is_file():
        text = metainfo.read_text(encoding="utf-8")
        checks = {
            "component id": "<id>org.swmcu.swmcu</id>" in text,
            "project license": "MIT" in text,
            "launchable desktop id": "org.swmcu.swmcu.desktop" in text,
            "binary provides": "<binary>swmcu</binary>" in text,
        }
        for name, ok in checks.items():
            record(ok, "linux: metainfo %s" % name, "")
    for required in (
        "packaging/linux/CPackConfig.cmake",
        "packaging/linux/README.md",
        "packaging/linux/flatpak/org.swmcu.swmcu.yml",
        "scripts/package-linux.sh",
    ):
        record((REPO_ROOT / required).is_file(), "linux: %s exists" % required, "")
    cpack_config = PACKAGING_DIR / "linux" / "CPackConfig.cmake"
    if cpack_config.is_file():
        text = cpack_config.read_text(encoding="utf-8")
        record("CPACK_PACKAGE_FILE_NAME" in text, "linux: CPack sets package file name", "")
        record("CPACK_DEBIAN_PACKAGE_SHLIBDEPS" in text, "linux: CPack DEB shlibdeps", "")
        record("CPACK_RPM_PACKAGE_LICENSE" in text, "linux: CPack RPM license", "")


def check_web() -> None:
    shell = PACKAGING_DIR / "web" / "shell.html"
    if shell.is_file():
        text = shell.read_text(encoding="utf-8")
        checks = {
            "qtLoad call": "qtLoad(" in text,
            "entry function placeholder": "@APPEXPORTNAME@" in text,
            "script placeholder": "@APPNAME@.js" in text,
            "preload placeholder": "@PRELOAD@" in text,
            "qtloader": "qtloader.js" in text,
        }
        for name, ok in checks.items():
            record(ok, "web: shell %s" % name, "")
    node = shutil.which("node")
    if node and shell.is_file():
        text = shell.read_text(encoding="utf-8")
        scripts = re.findall(r"<script(?![^>]*\bsrc=)[^>]*>(.*?)</script>", text, re.DOTALL)
        if scripts:
            inline = scripts[-1]
            inline = (
                inline.replace("@APPNAME@", "swmcu")
                .replace("@APPEXPORTNAME@", "swmcu_entry")
                .replace("@PRELOAD@", "preload: ['qt_plugins.json'],")
            )
            import tempfile

            with tempfile.NamedTemporaryFile("w", suffix=".js", delete=False) as handle:
                handle.write(inline)
                js_path = handle.name
            code, output = run_command([node, "--check", js_path])
            record(code == 0, "web: shell.html inline JavaScript syntax", "" if code == 0 else output[:300])
            try:
                Path(js_path).unlink()
            except OSError:
                pass
        else:
            record(False, "web: shell.html inline script", "no inline script found")
    else:
        record(True, "web: shell.html inline JavaScript syntax", "skipped (node not installed)")
    serve = PACKAGING_DIR / "web" / "serve.py"
    if serve.is_file():
        text = serve.read_text(encoding="utf-8")
        record("Cross-Origin-Opener-Policy" in text, "web: serve.py COOP header", "")
        record("Cross-Origin-Embedder-Policy" in text, "web: serve.py COEP header", "")
        code, output = run_command([sys.executable, "-m", "py_compile", str(serve)])
        record(code == 0, "web: serve.py compiles", "" if code == 0 else output[:200])
    for required in ("packaging/web/README.md", "scripts/package-web.sh"):
        record((REPO_ROOT / required).is_file(), "web: %s exists" % required, "")


def check_harmony() -> None:
    root = PACKAGING_DIR / "harmony"
    required = [
        "AppScope/app.json5",
        "AppScope/resources/base/element/string.json",
        "AppScope/resources/base/media/app_icon.png",
        "build-profile.json5",
        "hvigorfile.ts",
        "hvigor/hvigor-config.json5",
        "oh-package.json5",
        "entry/build-profile.json5",
        "entry/hvigorfile.ts",
        "entry/oh-package.json5",
        "entry/src/main/module.json5",
        "entry/src/main/ets/qability/QAbility.ets",
        "entry/src/main/ets/qabilitystage/QAbilityStage.ets",
        "entry/src/main/ets/common/QtAppConstants.ets",
        "entry/src/main/resources/base/media/layered_image.json",
        "entry/src/main/resources/base/media/foreground.png",
        "entry/src/main/resources/base/media/background.png",
        "entry/src/main/resources/base/media/startIcon.png",
        "NOTICE.md",
        "README.md",
    ]
    for relative in required:
        record((root / relative).is_file(), "harmony: %s exists" % relative, "")
    app_json = root / "AppScope/app.json5"
    if app_json.is_file():
        try:
            data = json.loads(strip_json5(app_json.read_text(encoding="utf-8")))
            app = data.get("app", {})
            record(app.get("bundleName") == "org.swmcu.swmcu", "harmony: bundleName", str(app.get("bundleName")))
            record(app.get("label") == "$string:app_name", "harmony: app label resource", str(app.get("label")))
        except Exception as error:  # noqa: BLE001
            record(False, "harmony: app.json5 parse", str(error))
    module_json = root / "entry/src/main/module.json5"
    if module_json.is_file():
        text = module_json.read_text(encoding="utf-8")
        checks = {
            "description sentinel": "%%INSERT_MODULE_DESCRIPTION%%" in text,
            "device types sentinel": "/* %%INSERT_DEVICE_TYPES%% */" in text,
            "permissions sentinel": "/* %%INSERT_PERMISSIONS%% */" in text,
            "QAbility entry": "./ets/qability/QAbility.ets" in text,
            "layered icon": "$media:layered_image" in text,
        }
        for name, ok in checks.items():
            record(ok, "harmony: module.json5 %s" % name, "")
    build_profile = root / "build-profile.json5"
    if build_profile.is_file():
        text = build_profile.read_text(encoding="utf-8")
        record('"signingConfigs": []' in text, "harmony: empty signingConfigs for deploy tool", "")
        record("/* %%INSERT_TARGET_SDK_VERSION%% */" in text, "harmony: target SDK sentinel", "")
        record("/* %%INSERT_COMPILE_SDK_VERSION%% */" in text, "harmony: compile SDK sentinel", "")
    for required_path in ("packaging/harmony/README.md", "scripts/package-harmony.sh"):
        record((REPO_ROOT / required_path).is_file(), "harmony: %s exists" % required_path, "")


def check_workflows() -> None:
    workflows = sorted(WORKFLOWS_DIR.glob("*.yml"))
    expected = {"ci.yml", "release.yml", "android.yml", "web.yml"}
    present = {path.name for path in workflows}
    for name in sorted(expected):
        record(name in present, "workflow: %s exists" % name, "")
    for path in workflows:
        text = path.read_text(encoding="utf-8")
        record("jobs:" in text, "workflow: %s has jobs" % path.name, "")
        record("actions/checkout" in text, "workflow: %s checks out repository" % path.name, "")
        if "on:" not in text and not text.lstrip().startswith("name:"):
            record(False, "workflow: %s has trigger" % path.name, "")
    # Ensure every workflow step uses an explicit shell or valid run syntax.
    for path in workflows:
        text = path.read_text(encoding="utf-8")
        if "powershell" in text and "shell:" not in text:
            record(False, "workflow: %s powershell steps set shell" % path.name, "")
    # Release pipeline must not hardcode a Qt patch version outside env.
    release = WORKFLOWS_DIR / "release.yml"
    if release.is_file():
        text = release.read_text(encoding="utf-8")
        record("QT_VERSION" in text, "workflow: release uses QT_VERSION env", "")


def check_docs() -> None:
    for name in ("BUILDING.md", "PACKAGING.md", "PLATFORMS.md"):
        path = DOCS_DIR / name
        record(path.is_file(), "docs: docs/%s exists" % name, "")
    readme = PACKAGING_DIR / "README.md"
    record(readme.is_file(), "docs: packaging/README.md exists", "")
    for required in (
        ".github/pull_request_template.md",
        ".github/ISSUE_TEMPLATE/bug_report.md",
        ".github/ISSUE_TEMPLATE/feature_request.md",
    ):
        record((REPO_ROOT / required).is_file(), "docs: %s exists" % required, "")


# ---------------------------------------------------------------------------
# Repository hygiene
# ---------------------------------------------------------------------------
def scan_forbidden() -> None:
    hits: list[str] = []
    roots = [PACKAGING_DIR, SCRIPTS_DIR, WORKFLOWS_DIR, DOCS_DIR, REPO_ROOT / ".github"]
    for root in roots:
        if not root.is_dir():
            continue
        for path in sorted(root.rglob("*")):
            if not path.is_file():
                continue
            if path.suffix.lower() not in TEXT_SUFFIXES and path.name not in TEXT_NAMES:
                continue
            if path.name == "validate.py":
                continue
            try:
                text = path.read_text(encoding="utf-8")
            except UnicodeDecodeError:
                continue
            for pattern, label in FORBIDDEN_PATTERNS:
                for match in pattern.finditer(text):
                    line = text.count("\n", 0, match.start()) + 1
                    hits.append(
                        "%s:%d: %s (%s)"
                        % (path.relative_to(REPO_ROOT), line, match.group(0), label)
                    )
    record(not hits, "hygiene: no host-specific paths or user names", "; ".join(hits[:10]))


def check_hygiene_scripts() -> None:
    offenders: list[str] = []
    for script in sorted(SCRIPTS_DIR.glob("package-*.sh")):
        text = script.read_text(encoding="utf-8")
        for pattern in (r"\$\{?HOME\}?(?![A-Za-z0-9_])", r"~/", r"/Users/", r"/home/"):
            if re.search(pattern, text):
                offenders.append("%s matches %s" % (script.name, pattern))
    record(not offenders, "hygiene: package scripts avoid HOME and absolute user paths", "; ".join(offenders))


# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------
def main() -> int:
    print("swmcu packaging validation -- repo: %s" % REPO_ROOT)

    check_shell_scripts()
    check_powershell()

    # YAML
    for path in sorted(WORKFLOWS_DIR.glob("*.yml")):
        validate_yaml(path)
    for path in sorted(PACKAGING_DIR.glob("**/*.yml")) + sorted(PACKAGING_DIR.glob("**/*.yaml")):
        validate_yaml(path)

    # JSON / JSON5
    for path in sorted(REPO_ROOT.glob("packaging/**/*.json")):
        check_json(path)
    for path in sorted(REPO_ROOT.glob("packaging/**/*.json5")):
        check_json5(path)
    for path in sorted((REPO_ROOT / ".github").glob("**/*.json")):
        check_json(path)

    # XML / plist
    for pattern in ("packaging/**/*.xml", "packaging/**/*.plist", "packaging/**/*.plist.in", "packaging/**/*.storyboard"):
        for path in sorted(REPO_ROOT.glob(pattern)):
            validate_xml(path)
    for pattern in ("packaging/**/*.plist", "packaging/**/*.plist.in"):
        for path in sorted(REPO_ROOT.glob(pattern)):
            validate_plist(path)

    check_android()
    check_ios()
    check_macos()
    check_windows()
    check_linux()
    check_web()
    check_harmony()
    check_workflows()
    check_docs()
    scan_forbidden()
    check_hygiene_scripts()

    failures = [item for item in results if not item[0]]
    print()
    print("Summary: %d checks, %d passed, %d failed" % (len(results), len(results) - len(failures), len(failures)))
    if failures:
        print("Failures:")
        for _, name, detail in failures:
            print("  - %s: %s" % (name, detail))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
