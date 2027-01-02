"""Compare cutscene diagnostics from two runs of the same route.

Pass a baseline log and a candidate log recorded with the same campaign
entry point, chapter selection and capture options. The result covers
playback diagnostics. It cannot establish what was visible on screen.
"""
import argparse
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path
import re
import sys


FIELDS = re.compile(r"(\w+)=([^\s]+)")
KINDS = {"IGC_LOAD", "IGC_END", "IGC_PANEL", "IGC_POSE", "IGC_EVENT"}


@dataclass
class Cut:
    load: dict[str, str]
    end: dict[str, str] = field(default_factory=dict)
    panels: Counter = field(default_factory=Counter)
    events: Counter = field(default_factory=Counter)
    poses: Counter = field(default_factory=Counter)
    pose_errors: int = 0


def cuts(path: Path) -> dict[tuple[str, int], Cut]:
    result: dict[tuple[str, int], Cut] = {}
    occurrences: Counter = Counter()
    current: Cut | None = None
    with path.open(encoding="utf-8-sig", errors="replace") as file:
        for line in file:
            kind, _, tail = line.partition(" ")
            if kind not in KINDS:
                continue
            values = dict(FIELDS.findall(tail))
            if kind == "IGC_LOAD":
                name = values.get("igc")
                if not name:
                    raise ValueError(f"IGC_LOAD without a scene name in {path}")
                occurrences[name] += 1
                current = result[name, occurrences[name]] = Cut(values)
                continue
            if current is None:
                continue
            if kind == "IGC_END" and values.get("igc") == current.load["igc"]:
                current.end = values
                current = None
            elif kind == "IGC_EVENT":
                current.events[tuple(values.get(key, "") for key in ("entity", "frame", "hash"))] += 1
            elif kind == "IGC_PANEL":
                current.panels[tuple(values.get(key, "") for key in ("packet", "name", "frames", "cameras"))] += 1
            elif kind == "IGC_POSE":
                if "error" in values:
                    current.pose_errors += 1
                else:
                    current.poses[tuple(values.get(key, "") for key in ("packet", "instance", "rig"))] += 1
    if not result:
        raise ValueError(f"No IGC_LOAD entries in {path}")
    return result


def has_signal(cut: Cut, key: str) -> bool:
    return int(cut.end.get(key, "0")) > 0


def compare(base: Cut, candidate: Cut) -> list[str]:
    issues = []
    if base.end and not candidate.end:
        issues.append("missing IGC_END")
    elif candidate.end and base.end.get("natural") != candidate.end.get("natural"):
        issues.append("different cut exit")
    for key in ("camera_frames", "posed_frames", "sounds"):
        if has_signal(base, key) and not has_signal(candidate, key):
            issues.append(f"lost {key}")
    for key in ("unresolved", "unresolved_objects"):
        before = int(base.load.get(key, "0"))
        after = int(candidate.load.get(key, "0"))
        if after > before:
            issues.append(f"{key} increased from {before} to {after}")
    if candidate.pose_errors > base.pose_errors:
        issues.append(f"{candidate.pose_errors - base.pose_errors} more pose errors")
    for name in ("panels", "events", "poses"):
        before, after = getattr(base, name), getattr(candidate, name)
        missing = list((before - after).items())
        if missing:
            examples = ", ".join(f"{'/'.join(fields)} x{count}" for fields, count in missing[:3])
            issues.append(f"lost {sum(count for _, count in missing)} {name} ({examples})")
    return issues


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    args = parser.parse_args()
    try:
        base, candidate = cuts(args.baseline), cuts(args.candidate)
    except (OSError, ValueError) as error:
        parser.exit(2, f"{error}\n")
    changed = 0
    for key, previous in base.items():
        issues = compare(previous, candidate[key]) if key in candidate else ["scene occurrence missing"]
        if issues:
            changed += 1
            print(f"{key[0]} #{key[1]} - {'; '.join(issues)}")
    additional = candidate.keys() - base.keys()
    for name, occurrence in sorted(additional):
        print(f"{name} #{occurrence} - candidate only")
    print(f"Baseline {len(base)} | Candidate {len(candidate)} | Changed {changed} | Candidate only {len(additional)}")
    return 1 if changed else 0


if __name__ == "__main__":
    sys.exit(main())
