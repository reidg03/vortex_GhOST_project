#!/usr/bin/env python3

import argparse
import re
import sys
from collections import Counter, defaultdict
from dataclasses import dataclass
from pathlib import Path
from typing import Iterable


ISSUE_RE = re.compile(
    r"^TRACE\s+(\d+):\s+(\S+)-pipeline issue:\s+(.*)$"
)
CID_RE = re.compile(r"\bcid=(\d+)")
WID_RE = re.compile(r"\bwid=(\d+)")
PC_RE = re.compile(r"\bPC=(0x[0-9a-fA-F]+)")
UUID_RE = re.compile(r"#(\d+)\)")


@dataclass(frozen=True)
class IssueEvent:
    cycle: int
    core: str
    cid: int
    wid: int
    pc: int
    uuid: int

    @property
    def warp_key(self):
        return self.core, self.cid, self.wid

    @property
    def identity(self):
        return self.warp_key, self.uuid


def parse_issue_events(lines: Iterable[str], source: str = "<log>") -> list[IssueEvent]:
    events = []
    for line_number, line in enumerate(lines, start=1):
        match = ISSUE_RE.match(line)
        if not match:
            continue

        cycle, core, details = match.groups()
        fields = (
            CID_RE.search(details),
            WID_RE.search(details),
            PC_RE.search(details),
            UUID_RE.search(details),
        )
        if any(field is None for field in fields):
            raise ValueError(f"{source}:{line_number}: malformed accepted-issue event")
        cid, wid, pc, uuid = fields
        events.append(IssueEvent(
            cycle=int(cycle),
            core=core,
            cid=int(cid.group(1)),
            wid=int(wid.group(1)),
            pc=int(pc.group(1), 16),
            uuid=int(uuid.group(1)),
        ))

    if not events:
        raise ValueError(f"{source}: no accepted pipeline issue events found; use --debug=3")
    return events


def read_issue_events(path: Path) -> list[IssueEvent]:
    with path.open(encoding="utf-8") as log_file:
        return parse_issue_events(log_file, str(path))


def analyze_issue_order(
    baseline_events: list[IssueEvent],
    ghost_events: list[IssueEvent],
) -> tuple[int, int]:
    baseline_ranks = {}
    baseline_events_by_id = {}
    ranks_by_warp = defaultdict(int)

    for event in baseline_events:
        key = event.warp_key
        identity = event.identity
        if identity in baseline_ranks:
            raise ValueError(f"duplicate baseline issue identity: warp={key}, UUID={event.uuid}")
        baseline_ranks[identity] = ranks_by_warp[key]
        baseline_events_by_id[identity] = event
        ranks_by_warp[key] += 1

    ghost_counts = Counter(event.identity for event in ghost_events)
    baseline_counts = Counter(baseline_events_by_id.keys())
    if baseline_counts != ghost_counts:
        missing = baseline_counts - ghost_counts
        extra = ghost_counts - baseline_counts
        raise ValueError(
            "baseline and GhOST accepted issue identities differ "
            f"(missing from GhOST: {dict(missing)}, extra in GhOST: {dict(extra)})"
        )

    next_expected = defaultdict(int)
    issued_ahead = defaultdict(set)
    ooo_count = 0

    for event in ghost_events:
        key = event.warp_key
        identity = event.identity
        rank = baseline_ranks.get(identity)
        if rank is None:
            raise ValueError(
                f"unmatched GhOST issue event: warp={key}, "
                f"PC=0x{event.pc:x}, UUID={event.uuid}"
            )
        baseline_event = baseline_events_by_id[identity]
        if event.pc != baseline_event.pc:
            raise ValueError(
                f"PC mismatch for warp={key}, UUID={event.uuid}: "
                f"baseline=0x{baseline_event.pc:x}, GhOST=0x{event.pc:x}"
            )

        expected = next_expected[key]
        if rank < expected or rank in issued_ahead[key]:
            raise ValueError(
                f"duplicate GhOST issue identity: warp={key}, UUID={event.uuid}, "
                f"baseline rank={rank}"
            )
        if rank > expected:
            ooo_count += 1
        issued_ahead[key].add(rank)
        while next_expected[key] in issued_ahead[key]:
            issued_ahead[key].remove(next_expected[key])
            next_expected[key] += 1

    if ghost_counts != baseline_counts:
        raise ValueError("not all baseline issue events were matched to GhOST events")

    return ooo_count, len(ghost_events)


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Measure accepted GhOST issue events issued ahead of baseline order."
    )
    parser.add_argument("--app", required=True, help="Application label for the result")
    parser.add_argument("--baseline", required=True, type=Path, help="Baseline SIMX --debug=3 log")
    parser.add_argument("--ghost", required=True, type=Path, help="GhOST SIMX --debug=3 log")
    args = parser.parse_args()

    try:
        baseline_events = read_issue_events(args.baseline)
        ghost_events = read_issue_events(args.ghost)
        ooo_count, total = analyze_issue_order(baseline_events, ghost_events)
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 1

    percentage = 100.0 * ooo_count / total
    print(f"| {args.app} | {ooo_count} | {total} | {percentage:.2f}% |")
    return 0


if __name__ == "__main__":
    sys.exit(main())
