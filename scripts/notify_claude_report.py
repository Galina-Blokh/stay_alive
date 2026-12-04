"""Notify the configured Claude cloud routine after a successful Pages deployment."""

import http.client
import json
import os
import re
import sys


REPOSITORY = "Galina-Blokh/stay_alive"
BUNDLE_URL = "https://galina-blokh.github.io/stay_alive/claude-report.html"
ANTHROPIC_HOST = "api.anthropic.com"
TRIGGER_URL = re.compile(
    r"https://api\.anthropic\.com(/v1/claude_code/routines/trig_[A-Za-z0-9]+/fire)"
)


def main():
    url = os.environ.get("CLAUDE_REPORT_TRIGGER_URL")
    token = os.environ.get("CLAUDE_REPORT_TRIGGER_TOKEN")
    if not url and not token:
        print("Claude Artifact synchronization is unconfigured.")
        return
    if not url or not token:
        raise SystemExit("Set both CLAUDE_REPORT_TRIGGER_URL and CLAUDE_REPORT_TRIGGER_TOKEN.")
    endpoint = TRIGGER_URL.fullmatch(url)
    if not endpoint or any(ord(ch) < 33 or ord(ch) > 126 for ch in token):
        raise SystemExit("Invalid Claude routine URL or token format.")

    run_id = os.environ.get("GITHUB_RUN_ID", "")
    if os.environ.get("GITHUB_REPOSITORY") != REPOSITORY or not re.fullmatch(r"[1-9][0-9]*", run_id):
        raise SystemExit("Expected a Stay Alive GitHub Actions deployment run.")
    digest = os.environ.get("REPORT_DIGEST", "")
    if not re.fullmatch(r"[0-9a-f]{64}", digest):
        raise SystemExit("Expected the deployed report revision.")

    body = json.dumps({"text": (
        f"Stay Alive Pages deployment run {run_id} succeeded. "
        f"Report revision: {digest} "
        f"Report: {BUNDLE_URL} "
        f"Deployment record: https://github.com/{REPOSITORY}/actions/runs/{run_id}"
    )})
    # A fire starts a new session. Send once and never redirect the bearer token.
    connection = http.client.HTTPSConnection(ANTHROPIC_HOST, timeout=20)
    try:
        connection.request("POST", endpoint.group(1), body=body, headers={
            "Authorization": f"Bearer {token}",
            "anthropic-beta": "experimental-cc-routine-2026-04-01",
            "anthropic-version": "2023-06-01",
            "Content-Type": "application/json",
        })
        status = connection.getresponse().status
    except (OSError, http.client.HTTPException):
        sys.exit("Could not confirm delivery of the notification to Claude.")
    finally:
        connection.close()
    if not 200 <= status < 300:
        raise SystemExit(f"Claude routine returned HTTP {status}.")
    print(f"Claude accepted the report notification for deployment {run_id}.")


if __name__ == "__main__":
    main()
