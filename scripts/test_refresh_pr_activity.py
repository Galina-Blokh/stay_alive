"""Regression tests for pagination and embedding public PR metadata in static HTML."""

from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import refresh_pr_activity as activity
from bundle_claude_report import report_revision
from pr_charts import render_charts


def open_pr(number):
    return {
        "number": number,
        "title": f"Change {number}",
        "state": "open",
        "draft": False,
        "updated_at": "2026-01-01T00:00:00Z",
    }


class LiveReportTests(unittest.TestCase):
    def test_revision_ignores_publication_time_and_tracks_new_prs(self):
        template = '<p id="pr-publication" class="note">Refreshed {} · <a href="/{}">run</a></p><p>PR #{}</p>'
        initial = report_revision(template.format("10:00", 10, 5))
        self.assertEqual(initial, report_revision(template.format("12:00", 11, 5)))
        self.assertNotEqual(initial, report_revision(template.format("12:00", 11, 6)))

    def test_charts_handle_zero_and_same_day_merges(self):
        self.assertIn("first merge", render_charts([], []))
        detail = dict(number=14, created_at="2026-12-04T10:00:00Z", merged_at="2026-12-04T10:00:00Z",
                      additions=0, deletions=0, changed_files=0, commits=1)
        charts = render_charts([detail], [detail])
        self.assertIn("1 merged by 2026-12-04", charts)
        self.assertIn("PR #14: 0 lines, 0s", charts)
        self.assertIn('<td>0</td><td>1</td><td>0</td><td>0s</td>', charts)
        draft = {**detail, "merged_at": None}
        charts = render_charts([draft], [draft])
        self.assertNotIn("<circle", charts)
        self.assertIn("<td>—</td>", charts)

    def test_pagination_keeps_all_prs_and_limits_detail_calls(self):
        rows = [open_pr(number) for number in range(1, 103)]
        details = [{**row, "changed_files": 1} for row in reversed(rows[-12:])]
        with patch.object(activity, "fetch_json", side_effect=[rows[:100], rows[100:], *details]) as fetch:
            pulls, actual_details = activity.fetch_pull_requests("test-token")
        self.assertEqual(len(pulls), 102)
        self.assertEqual(actual_details, details)
        self.assertEqual(pulls[-1], details[0])
        urls = [args[0] for args, _ in fetch.call_args_list]
        self.assertTrue(urls[0].endswith("page=1"))
        self.assertTrue(urls[1].endswith("page=2"))
        self.assertEqual(urls[2:], [f"{activity.API_URL}/{row['number']}" for row in details])

    def test_render_escapes_titles_counts_all_states_and_limits_table(self):
        rows = [open_pr(number) for number in range(1, 28)]
        rows[-1].update(title="<b>Tea & toast</b>", draft=True, html_url="javascript:alert(1)")
        rows[-2].update(state="closed", merged_at="2026-01-01T00:00:00Z")
        rows[-3].update(state="closed", merged_at=None)
        with patch.object(activity, "render_charts", return_value=""):
            html = activity.render_activity(rows, [])
        self.assertIn("25 of 27", html)
        self.assertIn(f'{activity.REPO_URL}/pull/27">#27 &lt;b&gt;Tea &amp; toast&lt;/b&gt;', html)
        self.assertNotIn("javascript:", html)
        self.assertNotIn('/pull/2"', html)
        self.assertIn("<td>Draft</td>", html)
        self.assertIn("<td>Merged</td>", html)
        self.assertIn("<td>Closed without merge</td>", html)
        self.assertIn("<b>25</b>", html)

    def test_replacement_preserves_surrounding_bytes_and_rejects_ambiguous_markers(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "index.html"
            original = f"archive\r\n{activity.BEGIN}\r\nold\r\n{activity.END}\r\nfooter".encode()
            path.write_bytes(original)
            activity.refresh_report(path, "new\nchart")
            expected = original.replace(b"old", b"new\r\nchart")
            self.assertEqual(path.read_bytes(), expected)
            activity.refresh_report(path, "new\nchart")
            self.assertEqual(path.read_bytes(), expected)
            malformed = expected + activity.BEGIN.encode()
            path.write_bytes(malformed)
            with self.assertRaises(ValueError):
                activity.refresh_report(path, "partial")
            self.assertEqual(path.read_bytes(), malformed)


if __name__ == "__main__":
    unittest.main()
