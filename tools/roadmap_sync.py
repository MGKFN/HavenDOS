#!/usr/bin/env python3
"""docs/roadmap/plan_1_0.py -> docs/roadmap/ROADMAP-1.0.md, and with
--github, the repo's milestones and issues (made once, matched by title).

    python3 tools/roadmap_sync.py            # write the markdown
    python3 tools/roadmap_sync.py --github   # also milestones + issues (gh api)
"""
import datetime, importlib.util, json, os, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
spec = importlib.util.spec_from_file_location("plan", os.path.join(ROOT, "docs", "roadmap", "plan_1_0.py"))
plan = importlib.util.module_from_spec(spec); spec.loader.exec_module(plan)
REPO = "MGKFN/HavenDOS"


def d(s):
    return datetime.date.fromisoformat(s).strftime("%-d %b %Y")


def markdown():
    L = ["# HavenDOS 1.0: the plan", "",
         "**HavenDOS 1.0 ships on 13 March 2027.** It's the first Stable release of",
         "HavenDOS 1 (27H1 \"Brandaris\"), and the aim is a full OS you can use",
         "every day on a real laptop.", "",
         "This file is generated from `docs/roadmap/plan_1_0.py` by",
         "`tools/roadmap_sync.py`. The GitHub milestones and issues come from the",
         "same file.", "",
         "## At a glance", "",
         "| Beta | Dates | What |", "| --- | --- | --- |"]
    for m in plan.MILESTONES:
        L.append(f"| **{m['version']}** {m['name']} | {d(m['from'])} – {d(m['due'])} | {m['goal']} |")
    v = plan.DEV64
    L.append(f"| *{v['version']}* | {d(v['from'])} – {d(v['due'])}, alongside | {v['goal']} |")
    L += ["", "## How releases come out", "",
          "- **Small Beta releases whenever there's something to test** (0.9.16.1, 0.9.16.2, …),",
          "  each one tested on the HP. This is how Wi-Fi got working.",
          "- **A milestone Beta about every 9 to 10 days** (0.9.17 to 0.9.22; the last two get about 13 days). Each one has a",
          "  GitHub milestone with an issue for every item. Everything is planned for",
          "  1.0 (Kyan, 14 Dec 2026); the date stays on 13 March.",
          "- **Feature freeze on 27 February** (moved from 20 Feb, Kyan 14 Dec). After that, only bug fixes go in.",
          "- **Three release candidates:** RC1 on 28 Feb, RC2 on 2 Mar (a week of daily use",
          "  on the HP) and RC3 on 9 Mar. Then 1.0 on 13 March.", ""]
    for m in plan.MILESTONES + [plan.DEV64]:
        L += [f"## {m['version']}: {m['name']}", "", f"*{d(m['from'])} – {d(m['due'])}.* {m['goal']}", ""]
        L += [f"- **{t}.** {b}" for t, b in m["items"]]
        L.append("")
    L += ["## If time runs out", "",
          "The date stays the same and the scope shrinks. Items are cut in this order:", ""]
    L += [f"{i}. {c}" for i, c in enumerate(plan.CUT_ORDER, 1)]
    L += ["", "## After 1.0", "",
          "**The goal (Kyan, 14 Dec 2026):** HavenDOS as an alternative to Windows and",
          "Linux, but simpler. 1.0 is the simple daily OS; 27H2 is where it becomes a",
          "real alternative.", "",
          "- **1.1:** whatever was cut, 64-bit by default once it's ready,",
          "  and more Store apps.",
          "- **27H2 \"Lange Jaap\": the alternative.**",
          "  - A real browser with JavaScript, so the modern web works (video sites, web apps, banking).",
          "  - Apps kept apart (memory protection and processes), so one app can't crash the system.",
          "  - More hardware: tested on more laptops and desktops, not only the HP.", ""]
    return "\n".join(L)


def gh(*args, data=None):
    cmd = ["gh", "api", *args]
    r = subprocess.run(cmd, input=json.dumps(data) if data else None, capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f"gh api {' '.join(args)}: {r.stderr.strip() or r.stdout.strip()}")
    return json.loads(r.stdout) if r.stdout.strip() else None


def pages(path):
    out, n = [], 1
    while True:
        got = gh(f"{path}{'&' if '?' in path else '?'}per_page=100&page={n}")
        out += got
        if len(got) < 100:
            return out
        n += 1


def github():
    """Milestones are matched by version, issues by item title, so a plan
    change renames and moves them instead of making duplicates."""
    have = {m["title"].split(" – ")[0]: m for m in pages(f"repos/{REPO}/milestones?state=all")}
    issues = {}
    for i in pages(f"repos/{REPO}/issues?state=all"):
        if "pull_request" not in i and i["title"].startswith("[") and "] " in i["title"]:
            issues[i["title"].split("] ", 1)[1]] = i
    for m in plan.MILESTONES + [plan.DEV64]:
        title = f"{m['version']} – {m['name']}"
        want = {"title": title, "description": m["goal"], "due_on": m["due"] + "T23:00:00Z"}
        ms = have.get(m["version"])
        if not ms:
            ms = gh(f"repos/{REPO}/milestones", "--method", "POST", "--input", "-", data=want)
            print("milestone", title)
        elif (ms["title"], ms["description"], ms["due_on"][:10]) != (title, m["goal"], m["due"]):
            ms = gh(f"repos/{REPO}/milestones/{ms['number']}", "--method", "PATCH", "--input", "-", data=want)
            print("milestone updated", title)
        for t, b in m["items"]:
            it = f"[{m['version']}] {t}"
            body = b + "\n\nPart of the road to HavenDOS 1.0 (docs/roadmap/ROADMAP-1.0.md)."
            old = issues.get(t)
            if not old:
                gh(f"repos/{REPO}/issues", "--method", "POST", "--input", "-",
                   data={"title": it, "body": body, "milestone": ms["number"]})
                print("  issue", it)
            elif old["title"] != it or (old["milestone"] or {}).get("number") != ms["number"] or old["body"] != body:
                gh(f"repos/{REPO}/issues/{old['number']}", "--method", "PATCH", "--input", "-",
                   data={"title": it, "body": body, "milestone": ms["number"]})
                print("  issue moved", it)


if __name__ == "__main__":
    open(os.path.join(ROOT, "docs", "roadmap", "ROADMAP-1.0.md"), "w").write(markdown())
    print("wrote docs/roadmap/ROADMAP-1.0.md")
    if "--github" in sys.argv:
        github()
