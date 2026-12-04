"""Render pull request charts for the static Pages deployment."""

from collections import Counter
from datetime import datetime
from math import log1p


def timestamp(value):
    return datetime.fromisoformat(value.replace("Z", "+00:00"))


def seconds_label(seconds):
    if seconds < 60:
        return f"{seconds}s"
    if seconds < 3600:
        return f"{seconds / 60:.1f}m"
    if seconds < 86400:
        return f"{seconds / 3600:.1f}h"
    return f"{seconds / 86400:.1f}d"


def plot(heading, legend, body):
    # Numeric ticks and the accompanying text/table convey the data without color.
    return (
        f'<figure class="live-chart"><figcaption>{heading}</figcaption>'
        f'<svg viewBox="0 0 420 160" role="img" aria-label="{legend}">'
        '<path class="axis" d="M55 12V127H399"/>'
        f'{body}</svg><p class="note">{legend}</p></figure>'
    )


def label(x, y, value, anchor="start"):
    return f'<text x="{x}" y="{y}" text-anchor="{anchor}">{value}</text>'


def merge_trend(prs):
    by_day = Counter(timestamp(pr["merged_at"]).date() for pr in prs if pr["merged_at"])
    if not by_day:
        return '<p>The cumulative merge chart starts with the first merge.</p>'
    start = min(timestamp(pr["created_at"]).date() for pr in prs)
    end = max(by_day)
    days = max(1, (end - start).days)
    total = sum(by_day.values())
    # Coalesce events landing on the same chart pixel to bound the size of a long history.
    by_x = Counter()
    for day, count in by_day.items():
        by_x[round(55 + 344 * (day - start).days / days)] += count
    points = ["M55 127"]
    count = 0
    for x, added in sorted(by_x.items()):
        count += added
        points.append(f"H{x}V{127 - 110 * count / total:.1f}")
    points.append("H399")
    body = f'<path class="trend" d="{" ".join(points)}"/>'
    body += label(49, 130, 0, "end") + label(49, 20, total, "end")
    body += label(55, 151, start.isoformat())
    if end != start:
        body += label(399, 151, end.isoformat(), "end")
    return plot("Cumulative merged pull requests", f"{total} merged by {end.isoformat()} (UTC).", body)


def scatter(rows):
    merged = [row for row in rows if row["seconds"] is not None]
    if not merged:
        return '<p>The size and merge-time plot starts when a PR in this sample merges.</p>'
    max_lines = max(1, max(row["lines"] for row in merged))
    max_seconds = max(1, max(row["seconds"] for row in merged))
    axis_time = next((s for s in (60, 3600, 86400, 604800, 2592000, 31536000) if s >= max_seconds), max_seconds)

    def y_position(seconds):
        return 127 - 110 * log1p(seconds) / log1p(axis_time)

    body = label(53, 151, 0) + label(399, 151, f"{max_lines:,} lines", "end")
    body += label(49, 130, "0s", "end") + label(49, 20, seconds_label(axis_time), "end")
    for row in merged:
        x = 55 + 344 * row["lines"] / max_lines
        y = y_position(row["seconds"])
        body += (f'<circle cx="{x:.1f}" cy="{y:.1f}" r="4.5">'
                 f'<title>PR #{row["number"]}: {row["lines"]:,} lines, '
                 f'{seconds_label(row["seconds"])}</title></circle>')
    return plot("Change size and time to merge",
                f'{len(merged)} merged in the sample. Lines changed run left to right. '
                'Time from opening to merge increases vertically on a log(1 + seconds) scale.', body)


def scope_and_table(rows):
    largest = max(1, max(max(row["files"], row["commits"]) for row in rows))
    bars = []
    records = []
    for row in rows:
        number, files, commits = row["number"], row["files"], row["commits"]
        bars.append(
            f'<li><b>#{number}</b><span class="paired-bars">'
            f'<i style="--share:{100 * files / largest:.2f}%"></i>'
            f'<i style="--share:{100 * commits / largest:.2f}%"></i></span>'
            f'<span>{files} / {commits}</span></li>'
        )
        elapsed = seconds_label(row["seconds"]) if row["seconds"] is not None else "—"
        records.append(f'<tr><th scope="row">#{number}</th><td>{files}</td><td>{commits}</td>'
                       f'<td>{row["lines"]:,}</td><td>{elapsed}</td></tr>')
    return ('<figure class="live-chart"><figcaption>Files changed and commits per PR</figcaption>'
            '<p class="note">Each pair shows files above and commits below on a shared scale. '
            'The numbers follow the same order.</p>'
            f'<ul class="scope-bars">{"".join(bars)}</ul></figure>'
            '<details><summary>Read the underlying PR chart values</summary><div class="table-wrap">'
            '<table><caption>Most recently opened PRs, newest first</caption><thead><tr>'
            '<th scope="col">PR</th><th scope="col">Files</th><th scope="col">Commits</th>'
            '<th scope="col">Lines added + deleted</th><th scope="col">Open to merge</th>'
            f'</tr></thead><tbody>{"".join(records)}</tbody></table></div></details>')


def render_charts(all_prs, recent_details):
    rows = []
    for pr in recent_details:
        seconds = None
        if pr["merged_at"]:
            seconds = int((timestamp(pr["merged_at"]) - timestamp(pr["created_at"])).total_seconds())
        rows.append(dict(number=int(pr["number"]), files=int(pr["changed_files"]), commits=int(pr["commits"]),
                         lines=int(pr["additions"]) + int(pr["deletions"]), seconds=seconds))
    charts = merge_trend(all_prs)
    if rows:
        charts += scatter(rows) + scope_and_table(rows)
    return (f'<h3>Delivery trends</h3><p>The merge trend covers the full history. '
            f'The size and scope charts cover the {len(rows)} most recently opened PRs.</p>'
            f'<div class="live-charts">{charts}</div>')
