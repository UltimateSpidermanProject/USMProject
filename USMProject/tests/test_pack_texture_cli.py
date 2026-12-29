#!/usr/bin/env python3
"""CLI regression tests; optional read-only corpus census and real DDS round trip.

Synthetic checks establish software behavior only. Corpus inputs are explicit,
and all extracted/modified assets stay in a fresh OS temporary directory.
Only aggregate results belong in the repository, never the generated assets.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import tempfile


def put(data, at, value):
    struct.pack_into("<I", data, at, value)


def fixture():
    # Independent serialized-vector fixture: two equal hashes, disjoint DDSs.
    counts = [0, 1, 2] + [0] * 12
    strides = [4, 16] + [12] * 11 + [32, 12]
    alignments = [4] + [8] * 13 + [4]
    cursor, starts = (0x40 + 0x2BC + 7) & ~7, []
    for count, stride, alignment in zip(counts, strides, alignments):
        cursor = (cursor + alignment - 1) & ~(alignment - 1)
        starts.append(cursor)
        cursor = (cursor + count * stride + 3) & ~3
    image = bytearray(136)
    for at, value in {0: 0x20534444, 4: 124, 8: 0x81007, 12: 4,
                      16: 4, 20: 8, 76: 32, 80: 4, 84: 0x31545844}.items():
        put(image, at, value)
    image[128:130] = b"\x00\xf8"  # Opaque red BC1 block.
    offsets = [cursor + 16, cursor + 16 + len(image) + 16]
    pack = bytearray([0xA1]) * (offsets[1] + len(image) + 16)
    pack[:cursor] = bytes(cursor)
    for i, version in enumerate([14, 589, 301, 585, 277]):
        put(pack, i * 4, version)
    put(pack, 0x18, 0x30)
    put(pack, 0x1C, cursor)
    put(pack, 0x30, ((cursor - 0x30 + 0x7BADBA5D) & 0x0FFFFFFF) | 0x70000000)
    put(pack, 0x38, cursor - 0x30)
    for i, count in enumerate(counts):
        pack[0x40 + i * 8 + 4] = count
        pack[0x40 + i * 8 + 7] = 1
    struct.pack_into("<4I", pack, starts[1], 0x11223344, 56, 0, 4)
    for i, offset in enumerate(offsets):
        struct.pack_into("<3I", pack, starts[2] + i * 12,
                         0x12345678, len(image) << 8 | 1, offset - cursor)
        pack[offset:offset + len(image)] = image
    return pack


def digest(path):
    sha = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(chunk)
    return sha.hexdigest()


class Runner:
    def __init__(self, tool):
        self.tool, self.checks = tool, 0

    def call(self, *args, error=False):
        process = subprocess.run([str(self.tool), *map(str, args)],
                                 capture_output=True, text=True, encoding="utf-8",
                                 timeout=120, check=False)
        if error:
            assert process.returncode != 0, (args, process.stdout)
            assert process.stderr.strip(), "rejection must explain why"
            self.checks += 1
            return process.stderr
        assert process.returncode == 0, (args, process.stderr)
        result = json.loads(process.stdout)
        self.checks += 1
        return result


def roundtrip(run, source, row, work):
    original_hash = digest(source)
    before = run.call("list", source, "--row", row)
    texture = before["textures"][0]
    assert texture["replaceable_v1"], texture
    extracted = work / "extracted"
    manifest = run.call("extract", source, "--row", row, "--out", extracted)
    assert json.loads((extracted / "manifest.json").read_text("utf-8")) == manifest
    dds = extracted / texture["file"]
    source_bytes = source.read_bytes()
    offset, size = texture["payload_offset"], texture["payload_bytes"]
    assert dds.read_bytes() == source_bytes[offset:offset + size]
    noop = work / "noop.PCPACK"
    no_change = run.call("replace", source, "--row", row, "--dds", dds, "--out", noop)
    assert no_change["noop"] and no_change["changed_image_bytes"] == 0
    assert noop.read_bytes() == source_bytes
    diagnostic = work / "magenta.dds"
    run.call("diagnostic", source, "--row", row, "--out", diagnostic)
    modified = work / source.name
    result = run.call("replace", source, "--row", row, "--dds", diagnostic, "--out", modified)
    assert not result["noop"] and result["changed_image_bytes"] > 0
    assert result["openusm_decode"] == "PASS"
    assert result["decoded_mips"] == texture["mip_levels"]
    verified = run.call("verify", source, "--row", row, "--modified", modified)
    assert verified == result
    edited_bytes = modified.read_bytes()
    assert len(edited_bytes) == len(source_bytes)
    assert source_bytes[:offset + 128] == edited_bytes[:offset + 128]
    assert source_bytes[offset + size:] == edited_bytes[offset + size:]
    assert edited_bytes[offset + 128:offset + size] == diagnostic.read_bytes()[128:]
    for pack, name in [(source, "original.bmp"), (modified, "magenta.bmp")]:
        run.call("preview", pack, "--row", row, "--out", work / name)
    # Independent visible positive control against the output of the USMProject
    # decoder: EVERY pixel is opaque magenta, not just "DDS parsing succeeded".
    bmp = (work / "magenta.bmp").read_bytes()
    assert bmp[:2] == b"BM"
    assert bmp[54:] == b"\xff\x00\xff\xff" * (texture["width"] * texture["height"])
    assert digest(source) == original_hash, "source pack changed"
    return {"pack": source.name, "row": row, "name_hash": texture["name_hash"],
            "width": texture["width"], "height": texture["height"],
            "format": texture["format"], "mip_levels": texture["mip_levels"],
            "source_sha256": original_hash, "modified_sha256": digest(modified),
            "changed_image_bytes": result["changed_image_bytes"],
            "outside_image_changed_bytes": 0, "source_unchanged": True,
            "noop_byte_identical": True, "openusm_all_mips_decode": "PASS",
            "openusm_diagnostic_pixels": "ALL_OPAQUE_MAGENTA",
            "retail_runtime": "UNKNOWN", "artifacts": str(work)}


def synthetic(run, work):
    source = work / "fixture.PCPACK"
    source.write_bytes(fixture())
    listing = run.call("list", source)
    assert listing["texture_rows"] == listing["dds_parsed"] == listing["replaceable_v1"] == 2
    assert listing["textures"][0]["name_hash"] == listing["textures"][1]["name_hash"]
    result = roundtrip(run, source, 1, work / "roundtrip")
    assert result["changed_image_bytes"] == 1
    diagnostic = work / "roundtrip" / "magenta.dds"
    for args in [[], ["replace", source], ["list", source, "--row", "-1"],
                 ["list", source, "--row", "2"], ["list", source, "--unknown", "1"],
                 ["list", source, "--row", "0", "--row", "1"],
                 ["list", source, "--dds", diagnostic]]:
        run.call(*args, error=True)
    # Existing files, input itself, directory output reuse, non-temp destinations.
    before_hash = digest(source)
    run.call("replace", source, "--row", 1, "--dds", diagnostic, "--out", source, error=True)
    run.call("extract", source, "--out", work / "roundtrip" / "extracted", error=True)
    repo = Path(__file__).resolve().parents[2]
    for output in [repo / "MUST_NOT_CREATE.PCPACK", Path.home() / "MUST_NOT_CREATE.PCPACK",
                   Path(tempfile.gettempdir())]:
        assert "output" in run.call("replace", source, "--row", 1, "--dds", diagnostic, "--out", output, error=True)
        assert not output.is_file()
    checkout = work / "checkout"
    (checkout / ".git").mkdir(parents=True)
    run.call("diagnostic", source, "--row", 1, "--out", checkout / "must-not-create.dds", error=True)
    assert not (checkout / "must-not-create.dds").exists()
    # Canonical paths must reject a temp symlink/junction into the repository.
    link = work / "repository-link"
    symlink_control = "NOT_AVAILABLE"
    try:
        link.symlink_to(repo, target_is_directory=True)
    except OSError:
        pass
    else:
        run.call("replace", source, "--row", 1, "--dds", diagnostic,
                 "--out", link / "MUST_NOT_CREATE.PCPACK", error=True)
        symlink_control = "REJECTED"
    corrupt = bytearray(source.read_bytes())
    corrupt[-1] ^= 1
    bad = work / "bad.PCPACK"
    bad.write_bytes(corrupt)
    run.call("verify", source, "--row", 1, "--modified", bad, error=True)
    assert digest(source) == before_hash
    return {"software_only": True, "cli_checks": run.checks,
            "duplicate_hash_row_selection": "PASS", "output_guards": "PASS",
            "symlink_escape_control": symlink_control}


def corpus(run, root, sample, row, work):
    if not root.is_dir():
        raise ValueError(f"corpus directory missing: {root}")
    packs = sorted(p for p in root.rglob("*") if p.is_file() and p.suffix.upper() == ".PCPACK")
    if not packs:
        raise ValueError("VACUOUS: no PCPACKs found")
    totals = {"packs_found": len(packs), "packs_parsed": 0,
              "texture_rows": 0, "dds_parsed": 0, "replaceable_v1": 0}
    for pack in packs:
        record = run.call("list", pack)
        totals["packs_parsed"] += 1
        for key in ["texture_rows", "dds_parsed", "replaceable_v1"]:
            totals[key] += record[key]
        if totals["packs_parsed"] % 100 == 0:
            print(f"corpus packs_parsed={totals['packs_parsed']}/{len(packs)}", flush=True)
    print(f"corpus positive control: {totals}", flush=True)
    if totals["dds_parsed"] == 0 or totals["replaceable_v1"] == 0:
        raise ValueError("VACUOUS: no positive DDS/replacement control")
    result = {"provenance": ["PCPACK_DIRECTORY", "DIFFERENTIAL", "SOURCE_CODE"], **totals}
    if sample is not None:
        if not sample.is_file() or sample.resolve() not in {p.resolve() for p in packs}:
            raise ValueError("sample must be a pack in the explicit corpus")
        listing = run.call("list", sample)
        candidates = [t for t in listing["textures"] if t["replaceable_v1"]]
        if row is None:
            candidates = [t for t in candidates if 64 <= t["width"] <= 1024 and 64 <= t["height"] <= 1024]
            if not candidates:
                raise ValueError("sample has no suitably sized editable texture; select --row explicitly")
            row = max(candidates, key=lambda t: t["width"] * t["height"])["vector_index"]
        result["roundtrip"] = roundtrip(run, sample, row, work / "retail-roundtrip")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tool", required=True, type=Path)
    parser.add_argument("--corpus", type=Path)
    parser.add_argument("--sample", type=Path)
    parser.add_argument("--row", type=int)
    args = parser.parse_args()
    if args.sample and not args.corpus:
        parser.error("--sample requires --corpus")
    work = Path(tempfile.mkdtemp(prefix="usmproject-texture-check-"))
    (work / "roundtrip").mkdir()
    run = Runner(args.tool.resolve())
    report = {"synthetic": synthetic(run, work)}
    if args.corpus:
        (work / "retail-roundtrip").mkdir()
        report["corpus"] = corpus(run, args.corpus, args.sample, args.row, work)
    report["cli_calls"] = run.checks
    with (work / "report.json").open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(report, stream, indent=2)
        stream.write("\n")
    print(json.dumps({"result": "PASS", "report": str(work / "report.json"), **report}, indent=2))


if __name__ == "__main__":
    main()
