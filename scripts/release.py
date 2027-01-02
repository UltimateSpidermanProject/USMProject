"""Helpers for the stable Windows release workflow. Run from the checkout root."""
import fnmatch
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import zipfile

REPO = "UltimateSpidermanProject/USMProject"
BASE = "v1.10.2"
PINS = {
    "USMProject-Windows.update": "a4723a7f3187aad0d22c2aedb8fdff82a7c62d90080407f28d983f75b74c88de",
    "USMProject-Original.update": "cd422967bbf2bb47d9503096bfca3cd442bb89073ace4c0d6da0b4bb881dfb14",
    "ffmpeg-8.1.4.tar.xz": "8155bdaf6640bfcec206d543a152832d1737a225eb64edf7d9e4f912f0f04bac",
}
PORTABLE = [f"USMProject-{edition}-Portable.{ext}"
            for edition in ("Windows", "Original") for ext in ("zip", "update")]
NAMES = [*PORTABLE, *PINS, "SHA256SUMS.txt"]


def require(condition, message):
    if not condition:
        raise SystemExit(message)


def gh(*args):
    return subprocess.check_output(["gh", *args], text=True).strip()


def api(path):
    return json.loads(gh("api", f"repos/{REPO}/{path}"))


def version(tag):
    require(re.fullmatch(r"v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)", tag),
            f"Invalid release tag {tag!r}")
    return tuple(map(int, tag[1:].split(".")))


def check_tag():
    tag = "v" + Path("launcher/version.txt").read_text().strip()
    current = version(tag)
    env = os.environ
    require(env["GITHUB_EVENT_NAME"] == "push" and env["GITHUB_REF"] == f"refs/tags/{tag}"
            and env["GITHUB_REPOSITORY"] == REPO, "Push a tag matching launcher/version.txt")
    sha = env["GITHUB_SHA"]
    # A fully qualified ref also resolves an annotated release tag.
    for ref in ("refs/heads/main", "refs/tags/" + tag):
        require(api("commits/" + ref)["sha"] == sha, f"{ref} must point to the release commit")
    require(current > version(api("releases/latest")["tag_name"]), "Choose a newer version")
    return tag


def digest(path):
    with path.open("rb") as stream:
        h = hashlib.sha256()
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
        return h.hexdigest()


def fetch(directory):
    # Reuse the multi-resolution icon as data, without executing the old launcher.
    import pefile
    assets = directory / "assets"
    assets.mkdir(parents=True)
    for name, expected in PINS.items():
        gh("release", "download", BASE, "-R", REPO, "-p", name, "-D", str(assets))
        require(digest(assets / name) == expected, f"Changed upstream asset {name}")
    archive = directory / PORTABLE[0]
    gh("release", "download", BASE, "-R", REPO, "-p", archive.name, "-D", str(directory))
    require(digest(archive) == "ee5a2028cac3d091da96fee3845b7df1345897bd3847a4076bffb9c7833b4704",
            "Unexpected icon source")
    with zipfile.ZipFile(archive) as z:
        pe = pefile.PE(data=z.read("USMProject.exe"))
    resources = {}
    for kind in pe.DIRECTORY_ENTRY_RESOURCE.entries:
        if kind.id in (3, 14):
            for item in kind.directory.entries:
                entry = item.directory.entries[0].data.struct
                resources[kind.id, item.id] = pe.get_data(entry.OffsetToData, entry.Size)
    group, = (v for (kind, _), v in resources.items() if kind == 14)
    count = struct.unpack_from("<H", group, 4)[0]
    header, pixels = bytearray(group[:6]), bytearray()
    for i in range(count):
        start = 6 + 14 * i
        size, icon_id = struct.unpack_from("<IH", group, start + 8)
        image = resources[3, icon_id]
        require(len(image) == size, "Invalid icon resource")
        header.extend(group[start:start+12] + struct.pack("<I", 6 + 16 * count + len(pixels)))
        pixels.extend(image)
    (directory / "GameIcon.ico").write_bytes(header + pixels)


def original(directory):
    patterns = ["USMProject/" + line + ("*" if line.endswith("/") else "")
                for line in Path("USMProject/remaster_files.txt").read_text().splitlines()
                if line and not line.startswith("#")]
    directory.mkdir()
    for name in subprocess.check_output(["git", "ls-files", "-z"]).decode().split("\0")[:-1]:
        if not any(fnmatch.fnmatchcase(name, p) for p in patterns):
            target = directory / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(name, target)
    require(not (directory / "USMProject/tools/remaster_viewer.inl").exists(), "Wrong edition")


def inventory(directory):
    require(sorted(p.name for p in directory.iterdir()) == sorted(NAMES), "Unexpected release files")
    hashes = {name: digest(directory / name) for name in NAMES}
    require(all(hashes[k] == v for k, v in PINS.items()), "Legacy manifest or FFmpeg mismatch")
    checks = (directory / NAMES[-1]).read_text(encoding="ascii").splitlines()
    require(sorted(checks) == sorted(f"{hashes[n]}  {n}" for n in NAMES[:-1]), "Invalid SHA256SUMS")
    return {n: (f"sha256:{hashes[n]}", (directory / n).stat().st_size, "uploaded") for n in NAMES}


def verify_remote(release, expected, tag, draft):
    require(release["tag_name"] == tag and release["draft"] == draft and not release["prerelease"],
            "Unexpected release state")
    assets = release["assets"]
    require(len(assets) == len(expected) and
            {a["name"]: (a["digest"], a["size"], a["state"]) for a in assets} == expected,
            "GitHub assets do not match the verified build")


def publish(directory):
    expected = inventory(directory)
    tag = check_tag()
    # Never replace assets, reuse another draft, delete a tag or force an update.
    data = json.loads(gh("api", "-X", "POST", f"repos/{REPO}/releases",
                         "-f", f"tag_name={tag}", "-f", f"target_commitish={os.environ['GITHUB_SHA']}",
                         "-f", f"name=USMProject {tag}", "-F", "draft=true",
                         "-F", "generate_release_notes=true"))
    endpoint = "releases/" + str(data["id"])
    gh("release", "upload", tag, "-R", REPO, *(str(directory / n) for n in NAMES))
    verify_remote(api(endpoint), expected, tag, True)
    check_tag()
    gh("api", "-X", "PATCH", f"repos/{REPO}/{endpoint}", "-F", "draft=false", "-f", "make_latest=true")
    public = api(endpoint)
    verify_remote(public, expected, tag, False)
    require(public["immutable"] and api("releases/latest")["id"] == data["id"],
            "Check the immutable release and latest channel immediately")
    print(public["html_url"])


if __name__ == "__main__":
    action = sys.argv[1]
    if action == "check":
        print(check_tag())
    else:
        {"original": original, "fetch": fetch, "publish": publish,
         "verify": inventory}[action](Path(sys.argv[2]))
