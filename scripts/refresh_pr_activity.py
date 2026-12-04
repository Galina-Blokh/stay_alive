"""Refresh the live PR section of the Stay Alive report from public GitHub data."""

import argparse
from collections import Counter
from dataclasses import dataclass
from datetime import datetime, timezone
from html import escape
import json
import os
from pathlib import Path
import tempfile
import time
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen

from pr_charts import render_charts


REPOSITORY = "Galina-Blokh/stay_alive"
REPO_URL = f"https://github.com/{REPOSITORY}"
API_URL = f"https://api.github.com/repos/{REPOSITORY}/pulls"
REPORT = Path(__file__).resolve().parents[1] / "docs" / "index.html"
BEGIN = "<!-- BEGIN LIVE PR ACTIVITY -->"
END = "<!-- END LIVE PR ACTIVITY -->"
RECENT_LIMIT = 25
CHART_LIMIT = 12
STATES = ("Open", "Merged", "Closed without merge")


@dataclass(frozen=True)
class PullRequest:
    number: int
    title: str
    status: str
    draft: bool
    updated: datetime

    @classmethod
    def from_api(cls, row):
        if row["state"] == "open":
            status = "Open"
        elif row["state"] == "closed":
            status = "Merged" if row["merged_at"] else "Closed without merge"
        else:
            raise ValueError(f"Unexpected pull request state: {row['state']!r}")
        return cls(
            number=int(row["number"]),
            title=row["title"],
            status=status,
            draft=status == "Open" and bool(row.get("draft")),
            updated=datetime.fromisoformat(row["updated_at"].replace("Z", "+00:00")),
        )


def fetch_json(url, token):
    headers = {
        "Accept": "application/vnd.github+json",
        "User-Agent": "stay-alive-report",
        "X-GitHub-Api-Version": "2026-03-10",
    }
    if token:
        headers["Authorization"] = f"Bearer {token}"
    for attempt in range(3):
        try:
            with urlopen(Request(url, headers=headers), timeout=30) as response:
                return json.load(response)
        except HTTPError as error:
            if attempt == 2 or error.code not in (429, 500, 502, 503, 504):
                raise
        except (URLError, TimeoutError):
            if attempt == 2:
                raise
        time.sleep(2 ** attempt)


def fetch_pull_requests(token):
    pulls = {}
    page = 1
    while True:
        url = f"{API_URL}?state=all&sort=created&direction=asc&per_page=100&page={page}"
        rows = fetch_json(url, token)
        for row in rows:
            pulls[int(row["number"])] = row
        if len(rows) < 100:
            break
        page += 1

    details = []
    for number in sorted(pulls, reverse=True)[:CHART_LIMIT]:
        detail = fetch_json(f"{API_URL}/{number}", token)
        if detail["number"] != number:
            raise ValueError(f"Expected details for pull request #{number}")
        pulls[number] = detail
        details.append(detail)
    return list(pulls.values()), details


def render_activity(all_prs, recent_details, run_id=None):
    pulls = [PullRequest.from_api(row) for row in all_prs]
    recent = sorted(pulls, key=lambda pr: (pr.updated, pr.number), reverse=True)[:RECENT_LIMIT]
    counts = Counter(pr.status for pr in pulls)
    total = len(pulls)
    lines = [
        '<section class="section wrap" id="live-pr-activity" aria-labelledby="live-pr-heading">',
        '<div class="section-head"><h2 id="live-pr-heading">Live pull request activity</h2>'
        f'<a href="{REPO_URL}/pulls?q=is%3Apr+sort%3Aupdated-desc">All PRs on GitHub</a></div>',
        '<p>This section refreshes from GitHub when pull requests change. '
        'The release retrospective and its cost and benchmark figures cover the original release.</p>',
    ]
    if run_id and run_id.isdecimal():
        refreshed = datetime.now(timezone.utc).strftime("%Y-%m-%d %H:%M UTC")
        lines.append(f'<p id="pr-publication" class="note">Refreshed {refreshed} · '
                     f'<a href="{REPO_URL}/actions/runs/{run_id}">Publication run</a></p>')
    lines += [f'<h3>Pull requests by status ({total:,} total)</h3>',
              '<ul class="bars" aria-label="Pull requests by status">']
    for status in STATES:
        count = counts[status]
        percent = 100 * count / total if total else 0
        lines.append(f'<li><span>{status}</span><span class="bar-track" aria-hidden="true">'
                     f'<i class="bar-fill" style="--share:{percent:.3f}%"></i></span><b>{count:,}</b></li>')
    lines.append('</ul>')
    lines.append(render_charts(all_prs, recent_details))
    if recent:
        caption = f"Most recently updated pull requests ({len(recent)} of {total:,})"
        lines.extend([
            '<div class="table-wrap" role="region" tabindex="0" aria-labelledby="live-pr-caption">',
            f'<table><caption id="live-pr-caption">{caption}</caption><thead><tr>',
            '<th scope="col">Pull request</th><th scope="col">Status</th>'
            '<th scope="col">Last updated (UTC)</th></tr></thead><tbody>',
        ])
        for pull in recent:
            updated = pull.updated.astimezone(timezone.utc)
            status = "Draft" if pull.draft else pull.status
            lines.append(
                f'<tr><th scope="row"><a href="{REPO_URL}/pull/{pull.number}">'
                f'#{pull.number} {escape(pull.title)}</a></th><td>{status}</td>'
                f'<td><time datetime="{updated.isoformat()}">{updated:%Y-%m-%d %H:%M} UTC</time></td></tr>'
            )
        lines.append('</tbody></table></div>')
    else:
        lines.append('<p>This repository has no pull requests yet.</p>')
    lines.append('</section>')
    return "\n".join(lines)


def refresh_report(path, section):
    original = path.read_bytes()
    before = BEGIN.encode()
    after = END.encode()
    if original.count(before) != 1 or original.count(after) != 1 or original.index(before) > original.index(after):
        raise ValueError(f"{path} must contain a single, ordered pair of live PR activity markers")
    start = original.index(before) + len(before)
    end = original.index(after)
    newline = b"\r\n" if b"\r\n" in original else b"\n"
    updated = original[:start] + newline + section.encode().replace(b"\n", newline) + newline + original[end:]
    if updated == original:
        return
    output = tempfile.NamedTemporaryFile(dir=path.parent, delete=False)
    temporary = Path(output.name)
    try:
        with output:
            output.write(updated)
        temporary.chmod(path.stat().st_mode)
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--report", type=Path, default=REPORT, help="HTML report with live PR markers")
    args = parser.parse_args()
    pulls, details = fetch_pull_requests(os.environ.get("GH_TOKEN") or os.environ.get("GITHUB_TOKEN"))
    refresh_report(args.report, render_activity(pulls, details, os.environ.get("GITHUB_RUN_ID")))
    print(f"Refreshed live activity for {len(pulls)} pull requests.")


if __name__ == "__main__":
    main()
