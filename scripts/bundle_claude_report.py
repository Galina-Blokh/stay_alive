"""Make a self-contained report suitable for publication as a Claude Artifact."""

import base64
from hashlib import sha256
import os
from pathlib import Path
import re


DOCS = Path(__file__).resolve().parents[1] / "docs"
PAGES = "https://galina-blokh.github.io/stay_alive/"


def build_bundle(docs):
    html = (docs / "index.html").read_text(encoding="utf-8")
    html = html.replace("<title>Stay Alive · Project report</title>",
                        "<title>Stay Alive — Project Retrospective</title>")
    css = (docs / "report.css").read_text(encoding="utf-8")
    html = html.replace('<link rel="stylesheet" href="report.css">', f"<style>\n{css}\n</style>")
    # Deferred scripts in the Pages version run after parsing the full document.
    js = (docs / "report.js").read_text(encoding="utf-8")
    html = html.replace('<script src="report.js" defer></script>', "")
    html = html.replace("</body>", f"<script>\n{js}\n</script>\n</body>")

    def embed_plot(match):
        data = (docs / "plots" / match.group(1)).read_bytes()
        return 'src="data:image/png;base64,' + base64.b64encode(data).decode("ascii") + '"'

    html = re.sub(r'src="plots/([\w-]+\.png)"', embed_plot, html)
    for filename in ("usage.csv", "delivery.json"):
        html = html.replace(f'href="{filename}" download', f'href="{PAGES}{filename}"')
    html = html.replace("This section refreshes from GitHub when pull requests change.",
                        'These figures were captured when this edition was published. '
                        f'<a href="{PAGES}#live-pr-activity">See the latest PR activity</a>.')
    # Artifact previews are sandboxed. External links open their public destinations.
    html = html.replace('<a href="https://', '<a target="_blank" rel="noopener" href="https://')
    return html


def report_revision(report):
    # Two deployments of identical data have different timestamps and Actions links.
    stable_report = re.sub(r'<p id="pr-publication"[^>]*>.*?</p>', "", report, count=1)
    return sha256(stable_report.encode("utf-8")).hexdigest()


if __name__ == "__main__":
    report = build_bundle(DOCS)
    digest = report_revision(report)
    report = report.replace("</head>", f'<meta name="stay-alive-report-revision" content="{digest}">\n</head>', 1)
    (DOCS / "claude-report.html").write_text(report, encoding="utf-8")
    if output := os.environ.get("GITHUB_OUTPUT"):
        with open(output, "a", encoding="utf-8") as stream:
            stream.write(f"report_digest={digest}\n")
