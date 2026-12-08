import unittest

from ghost_ooo_percentage import IssueEvent, analyze_issue_order, parse_issue_events


def issue(cycle, wid, pc, uuid=None):
    if uuid is None:
        uuid = (wid << 32) | pc
    return IssueEvent(
        cycle=cycle,
        core="core0",
        cid=0,
        wid=wid,
        pc=pc,
        uuid=uuid,
    )


class GhostIssueOrderTests(unittest.TestCase):
    def test_counts_events_issued_ahead_of_earliest_unissued(self):
        baseline = [issue(i, 0, pc, 100 + pc) for i, pc in enumerate((1, 2, 3, 4, 5))]
        ghost = [issue(i, 0, pc, 100 + pc) for i, pc in enumerate((1, 3, 4, 5, 2))]

        self.assertEqual(analyze_issue_order(baseline, ghost), (3, 5))

    def test_in_order_stream_has_no_ooo_events(self):
        baseline = [issue(i, 0, pc) for i, pc in enumerate((1, 2, 3))]

        self.assertEqual(analyze_issue_order(baseline, baseline), (0, 3))

    def test_warps_are_counted_independently(self):
        baseline = [
            issue(0, 0, 1, 100),
            issue(1, 0, 2, 101),
            issue(2, 1, 10, 200),
            issue(3, 1, 11, 201),
        ]
        ghost = [
            issue(0, 0, 1, 100),
            issue(1, 1, 10, 200),
            issue(2, 1, 11, 201),
            issue(3, 0, 2, 101),
        ]

        self.assertEqual(analyze_issue_order(baseline, ghost), (0, 4))

    def test_repeated_pc_is_matched_by_uuid(self):
        baseline = [
            issue(0, 0, 0x10, 100),
            issue(1, 0, 0x20, 101),
            issue(2, 0, 0x10, 102),
        ]
        ghost = [
            issue(0, 0, 0x10, 100),
            issue(1, 0, 0x20, 101),
            issue(2, 0, 0x10, 102),
        ]

        self.assertEqual(analyze_issue_order(baseline, ghost), (0, 3))

    def test_rejects_different_per_warp_streams(self):
        baseline = [issue(0, 0, 1, 100), issue(1, 0, 2, 101)]
        ghost = [issue(0, 0, 1, 100), issue(1, 0, 3, 102)]

        with self.assertRaisesRegex(ValueError, "identities differ"):
            analyze_issue_order(baseline, ghost)

    def test_parses_only_accepted_issue_events(self):
        lines = [
            "TRACE 1: core0-pipeline issue-candidate: cid=0, wid=0, PC=0x10 (#1)\n",
            "TRACE 2: core0-pipeline issue: cid=0, wid=0, PC=0x14 (#2)\n",
        ]

        events = parse_issue_events(lines)

        self.assertEqual(
            [(event.cycle, event.pc, event.uuid) for event in events],
            [(2, 0x14, 2)],
        )


if __name__ == "__main__":
    unittest.main()
