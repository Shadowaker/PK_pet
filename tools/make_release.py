#!/usr/bin/env python3
"""Prepare a firmware release for GitHub [README "Making a release"].

Builds the firmware, checks it, and writes release/vX.Y.Z/ with the two files to attach to the
GitHub release: monster_pet.bin and version.json. Publishing stays by hand on github.com.
Run it in an ESP-IDF shell (. ~/esp/esp-idf/export.sh) on the PC that has the signing key, after
version.txt has been raised, committed and pushed.

  python3 tools/make_release.py --notes "Fixes the stuck menu"
  python3 tools/make_release.py --check                # every check, writes nothing
  python3 tools/make_release.py --usb-only --notes "New partition table: flash over USB"

Checks, in this order (it stops at the first failure):
  - firmware/version.txt is one line MAJOR.MINOR.PATCH (the board's rules, ota/ota_version.c);
  - firmware/ has no uncommitted changes (the release tag must point at what was built);
  - the version is newer than the latest published release and its tag doesn't exist yet;
  - after the build: signing and rollback are on, no test mode is (firmware/sdkconfig is
    git-ignored, so it is checked here);
  - the image is Mochi's (ESP32-S3, project monster_pet) and carries version.txt's version,
    as net_ota.c checks before installing;
  - its signature verifies, and the key is the one the boards trust (TRUSTED_KEY_DIGEST).
"""
import argparse
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import urllib.error
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FIRMWARE = os.path.join(ROOT, "firmware")
VERSION_TXT = os.path.join(FIRMWARE, "version.txt")
BUILD = os.path.join(FIRMWARE, "build")
IMAGE = os.path.join(BUILD, "monster_pet.bin")
BUILD_CONFIG = os.path.join(BUILD, "config", "sdkconfig.json")
RELEASES = os.path.join(ROOT, "release")
PROJECT = "monster_pet"

# SHA-256 of the public signing key in the signature block of firmware 0.9.0, the first signed
# build (espsecure.py signature_info_v2 firmware/build/monster_pet.bin, 2026-12-23). A board
# installs only updates signed with the key of the firmware it runs, so every release must carry
# this digest. If the key is ever replaced on purpose (lost key, README "Signing"), every board
# needs one USB flash with the new key, and then this line changes.
TRUSTED_KEY_DIGEST = "34b8b9b406a37e31f3325c7a72c144567f3fed5f5d782940d6084d9a669af9f8"

# ESP-IDF image layout (components/bootloader_support/include/esp_app_format.h and
# components/esp_app_format/include/esp_app_desc.h, v5.5.1): a 24-byte image header, the first
# segment's 8-byte header, then esp_app_desc_t.
IMAGE_MAGIC = 0xE9
CHIP_ID_ESP32S3 = 0x0009
APP_DESC_OFFSET = 24 + 8
APP_DESC_MAGIC = 0xABCD5432
APP_DESC_FMT = "<II8x32s32s16s16s32s"   # magic, secure_version, reserv1, version, project_name, time, date, idf_ver

NOTES_MAX = 79          # OTA_NOTES_MAX - 1 (ota/ota_version.h): the board cuts anything longer
NOTES_SCREEN = 50       # about two lines on the Updates page under "x.y.z is ready!"

# Build settings a release needs (name, required value), from build/config/sdkconfig.json.
REQUIRED_CONFIG = [
    ("SECURE_SIGNED_APPS_NO_SECURE_BOOT", True),
    ("SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT", True),
    ("SECURE_SIGNED_APPS_RSA_SCHEME", True),
    ("BOOTLOADER_APP_ROLLBACK_ENABLE", True),
    ("APP_PROJECT_VER_FROM_CONFIG", False),   # the version must come from version.txt
    ("PET_HW_TEST", False),
    ("PET_IMU_CAL", False),
    ("PET_SLEEP_ON_USB", False),
    ("PET_SLEEP_DEBUG", False),
    ("PET_UI_START_EXPR", 0),
]

_warnings = []


def die(msg):
    print(f"\nmake_release: STOP: {msg}", file=sys.stderr)
    sys.exit(1)


def warn(msg):
    _warnings.append(msg)
    print(f"  warning: {msg}")


def ok(msg):
    print(f"  ok: {msg}")


# ------------------------------------------------------------------ versions

_NUMBER = r"(0|[1-9][0-9]{0,4})"
_VERSION_RE = re.compile(rf"v?{_NUMBER}\.{_NUMBER}\.{_NUMBER}")


def parse_version(s):
    """As ota_version_parse(): MAJOR.MINOR.PATCH, optional leading 'v', numbers 0..65535 without
    leading zeros. Returns a tuple, or None."""
    m = _VERSION_RE.fullmatch(s)
    if m is None:
        return None
    v = tuple(int(x) for x in m.groups())
    return v if all(x <= 65535 for x in v) else None


def read_version_txt():
    with open(VERSION_TXT, encoding="utf-8") as fh:
        lines = fh.read().splitlines()
    if len(lines) != 1:
        die(f"firmware/version.txt must be exactly one line, found {len(lines)}")
    s = lines[0]
    if s.startswith("v"):
        die(f"firmware/version.txt says '{s}': write it without the 'v' (the board compares the "
            "image's version with version.json's without it)")
    if parse_version(s) is None:
        die(f"firmware/version.txt says '{s}', not MAJOR.MINOR.PATCH (e.g. 0.9.1)")
    return s


# ------------------------------------------------------------------ git and GitHub

def git(*args):
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True)


def check_git(allow_dirty):
    st = git("status", "--porcelain", "--", "firmware")
    if st.returncode != 0:
        die(f"git status failed: {st.stderr.strip()}")
    if st.stdout.strip():
        changed = ", ".join(line[3:] for line in st.stdout.splitlines())
        if not allow_dirty:
            die(f"firmware/ has uncommitted changes ({changed}). Commit and push them first: the "
                "release tag must point at the code that was built. (--allow-dirty for a test build "
                "that won't be published.)")
        warn(f"uncommitted changes in firmware/ ({changed}): don't publish this build")
    else:
        ok("firmware/ has no uncommitted changes")
    head = git("rev-parse", "HEAD").stdout.strip()
    up = git("rev-parse", "@{u}")
    if up.returncode != 0:
        warn("this branch has no upstream on GitHub: push it before publishing")
    elif up.stdout.strip() != head:
        warn("this commit isn't the one GitHub has (as of your last push or fetch): push first, "
             "the release tag is made on main")
    else:
        ok(f"commit {head[:7]} is pushed")


def repo_url():
    """CONFIG_PET_OTA_REPO_URL from firmware/sdkconfig: where the boards look for releases."""
    path = os.path.join(FIRMWARE, "sdkconfig")
    try:
        with open(path, encoding="utf-8") as fh:
            m = re.search(r'^CONFIG_PET_OTA_REPO_URL="([^"]+)"', fh.read(), re.M)
    except FileNotFoundError:
        die("firmware/sdkconfig is missing: run idf.py build in firmware/ once")
    if m is None:
        die("CONFIG_PET_OTA_REPO_URL isn't in firmware/sdkconfig: run idf.py build in firmware/ once")
    return m.group(1)


def check_github(repo, version):
    """The board's own check: releases/latest/download/version.json. Then: is the tag still free?"""
    url = f"{repo}/releases/latest/download/version.json"
    try:
        with urllib.request.urlopen(url, timeout=20) as r:
            body = r.read(4096).decode("utf-8", "replace")
    except urllib.error.HTTPError as e:
        if e.code != 404:
            die(f"GitHub answered {e.code} for {url} (--offline skips the GitHub checks)")
        body = None
    except (urllib.error.URLError, TimeoutError, OSError) as e:
        die(f"can't reach GitHub ({e}); --offline skips the GitHub checks")
    if body is None:
        ok("no release published yet")
    else:
        try:
            latest = json.loads(body)["version"]
            latest_v = parse_version(latest)
        except (ValueError, KeyError, TypeError):
            die(f"the latest release's version.json is unreadable: {body[:200]!r}")
        if latest_v is None:
            die(f"the latest release's version.json has a bad version: {latest!r}")
        if parse_version(version) <= latest_v:
            die(f"{version} isn't newer than the latest release {latest}: boards install only strictly "
                "newer versions. Raise firmware/version.txt (README 'Versioning rules').")
        ok(f"newer than the latest release {latest}")

    tag = f"v{version}"
    env = dict(os.environ, GIT_TERMINAL_PROMPT="0")
    r = subprocess.run(["git", "ls-remote", "--tags", repo, f"refs/tags/{tag}"],
                       cwd=ROOT, capture_output=True, text=True, env=env, timeout=30)
    if r.returncode != 0:
        die(f"git ls-remote {repo} failed: {r.stderr.strip()} (--offline skips the GitHub checks)")
    if r.stdout.strip():
        die(f"the tag {tag} already exists on GitHub (perhaps from a deleted release). Tags are never "
            "reused: raise firmware/version.txt.")
    ok(f"tag {tag} is free")


# ------------------------------------------------------------------ build and image

def build():
    print("\nBuilding (idf.py build in firmware/) ...", flush=True)
    r = subprocess.run(["idf.py", "build"], cwd=FIRMWARE)
    if r.returncode != 0:
        die("idf.py build failed")


def check_config():
    try:
        with open(BUILD_CONFIG, encoding="utf-8") as fh:
            cfg = json.load(fh)
    except FileNotFoundError:
        die("firmware/build/config/sdkconfig.json is missing: build first")
    bad = [f"CONFIG_{k} is {cfg.get(k)!r}, needs {want!r}" for k, want in REQUIRED_CONFIG if cfg.get(k) != want]
    if bad:
        die("the build config isn't fit for a release:\n    " + "\n    ".join(bad))
    ok("build config: signed, rollback on, no test modes")
    return cfg


def _cstr(b):
    return b.split(b"\0", 1)[0].decode("utf-8", "replace")


def read_app_desc(data):
    """Header and app description of an ESP-IDF app image (see the layout note at the top)."""
    if len(data) < APP_DESC_OFFSET + struct.calcsize(APP_DESC_FMT) or data[0] != IMAGE_MAGIC:
        return None
    chip_id = struct.unpack_from("<H", data, 12)[0]
    magic, _, version, project, time_s, date_s, idf = struct.unpack_from(APP_DESC_FMT, data, APP_DESC_OFFSET)
    if magic != APP_DESC_MAGIC:
        return None
    return {"chip_id": chip_id, "version": _cstr(version), "project": _cstr(project),
            "built": f"{_cstr(date_s)} {_cstr(time_s)}", "idf": _cstr(idf)}


def check_image(version):
    try:
        with open(IMAGE, "rb") as fh:
            data = fh.read()
    except FileNotFoundError:
        die("firmware/build/monster_pet.bin is missing: build first")
    desc = read_app_desc(data)
    if desc is None:
        die("monster_pet.bin isn't an ESP-IDF app image")
    if desc["chip_id"] != CHIP_ID_ESP32S3:
        die(f"monster_pet.bin is for chip id {desc['chip_id']}, not the ESP32-S3")
    if desc["project"] != PROJECT:
        die(f"monster_pet.bin is project '{desc['project']}', not '{PROJECT}': the board would refuse it")
    if desc["version"] != version:
        die(f"monster_pet.bin says version '{desc['version']}', version.txt says '{version}': the board "
            "would refuse it. Build again (idf.py fullclean if it persists).")
    ok(f"image: {PROJECT} {version} for ESP32-S3, built {desc['built']}, ESP-IDF {desc['idf']}, "
       f"{len(data)} bytes")
    return data, desc


def espsecure(*args):
    exe = shutil.which("espsecure.py")
    if exe is None:
        die("espsecure.py not found: run this in an ESP-IDF shell (. ~/esp/esp-idf/export.sh)")
    return subprocess.run([exe, *args], capture_output=True, text=True)


def check_signature(cfg):
    key = os.path.normpath(os.path.join(FIRMWARE, cfg["SECURE_BOOT_SIGNING_KEY"]))
    if not os.path.isfile(key):
        die(f"signing key {os.path.relpath(key, ROOT)} is missing (README 'Signing')")
    r = espsecure("verify_signature", "--version", "2", "--keyfile", key, IMAGE)
    if r.returncode != 0 or "verification successful" not in r.stdout:
        die(f"the signature doesn't verify with {os.path.relpath(key, ROOT)}:\n{r.stdout}{r.stderr}")
    r = espsecure("signature_info_v2", IMAGE)
    m = re.search(r"Public key digest for block 0: ([0-9a-f ]+)", r.stdout)
    if r.returncode != 0 or m is None:
        die(f"can't read the signature block:\n{r.stdout}{r.stderr}")
    digest = m.group(1).replace(" ", "")
    if digest != TRUSTED_KEY_DIGEST:
        die(f"monster_pet.bin is signed with another key (digest {digest}). Boards running 0.9.0 or "
            f"later trust only the key with digest {TRUSTED_KEY_DIGEST} and would refuse this update. "
            "Use the original keys/mochi_signing_key.pem (README 'Signing').")
    ok("signature verifies; it is the key the boards trust")


# ------------------------------------------------------------------ release files

def check_notes(notes):
    if notes is None:
        return
    if "\n" in notes or "\r" in notes:
        die("--notes must be one line")
    if any(not (" " <= c <= "~") for c in notes):
        die("--notes may only use plain ASCII letters, digits and punctuation: Mochi's font has nothing else")
    if len(notes) > NOTES_MAX:
        die(f"--notes is {len(notes)} characters; the board keeps {NOTES_MAX}")
    if len(notes) > NOTES_SCREEN:
        warn(f"--notes is {len(notes)} characters: the Updates page may cut it with '...' "
             f"(about {NOTES_SCREEN} fit)")


def manifest(version, usb_only, notes):
    m = {"version": version, "usb_only": usb_only}
    if notes:
        m["notes"] = notes
    return json.dumps(m) + "\n"


def write_release(version, data, text):
    out = os.path.join(RELEASES, f"v{version}")
    if os.path.isdir(out):
        print(f"  (replacing the files in release/v{version}/)")
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "monster_pet.bin"), "wb") as fh:
        fh.write(data)
    with open(os.path.join(out, "version.json"), "w", encoding="utf-8") as fh:
        fh.write(text)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--notes", help="one short line for the Updates page, plain ASCII (e.g. \"Fixes the stuck menu\")")
    ap.add_argument("--usb-only", action="store_true",
                    help="new partition table or bootloader: boards only say that the release exists")
    ap.add_argument("--check", action="store_true", help="run every check, write nothing")
    ap.add_argument("--no-build", action="store_true", help="use the existing build instead of building")
    ap.add_argument("--offline", action="store_true", help="skip the GitHub checks (newer version, free tag)")
    ap.add_argument("--allow-dirty", action="store_true",
                    help="allow uncommitted changes in firmware/ (test builds, never to be published)")
    args = ap.parse_args()

    # Both come from the ESP-IDF shell; check now rather than after the GitHub checks.
    missing = [t for t in (["espsecure.py"] if args.no_build else ["idf.py", "espsecure.py"])
               if shutil.which(t) is None]
    if missing:
        die(f"{' and '.join(missing)} not found: run this in an ESP-IDF shell (. ~/esp/esp-idf/export.sh)")

    print("Checking the version and the repository")
    version = read_version_txt()
    ok(f"version.txt: {version}")
    check_notes(args.notes)
    check_git(args.allow_dirty)
    repo = repo_url()
    if args.offline:
        warn("--offline: GitHub not asked whether this version is newer and its tag is free")
    else:
        check_github(repo, version)

    if not args.no_build:
        build()
    print("\nChecking the build")
    cfg = check_config()
    if cfg.get("PET_OTA_REPO_URL") != repo:
        die(f"the build looks for updates at {cfg.get('PET_OTA_REPO_URL')}, firmware/sdkconfig says {repo}: build again")
    data, _ = check_image(version)
    check_signature(cfg)

    text = manifest(version, args.usb_only, args.notes)
    if args.check:
        print(f"\nAll checks passed (--check: nothing written). version.json would be: {text.strip()}")
    else:
        out = write_release(version, data, text)
        rel = os.path.relpath(out, ROOT)
        print(f"\nRelease files in {rel}/")
        print(f"  monster_pet.bin  {len(data)} bytes")
        print(f"  version.json     {text.strip()}")
        print(f"\nPublish on {repo}/releases/new :")
        print(f"  1. Tag: type v{version}, choose \"Create new tag: v{version} on publish\"; target: main")
        print(f"  2. Title: v{version}; description: a few words on what changed")
        print(f"  3. Attach both files from {rel}/ (drag them into the box)")
        print("  4. Pre-release unticked, \"Set as the latest release\" ticked; Publish release")
        print("  Then on Mochi: Settings > Updates > Check for update.")
    if _warnings:
        print(f"\n{len(_warnings)} warning(s):")
        for w in _warnings:
            print(f"  - {w}")


if __name__ == "__main__":
    main()
