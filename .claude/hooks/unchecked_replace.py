"""Claude Code's PreToolUse hook on Bash: refuses a Python script that replaces text in the repository's files without
checking that the text was there (docs/agents.md, Rules). str.replace of a text that is not found changes nothing and says
nothing.

It reads the call as JSON on stdin and answers a refusal as JSON on stdout; no answer lets the command run.
"""

import json
import re
import sys

REASON = (
    "This script replaces text in repository files without checking that the old text is there: a replace that finds "
    "nothing changes nothing, silently. For one or a few places use the Edit tool. For the same change in many places, "
    "check each: assert s.count(old) == 1 (or the number you expect) before s.replace(old, new)."
)

SCRIPT = re.compile(r"python3?\b[^\n]*?(?:<<-?\s*(['\"]?)(\w+)\1[^\n]*\n(?P<doc>.*?)^\s*\2\s*$|\s-c\s+(?P<q>['\"])(?P<arg>.*?)(?P=q))", re.M | re.S)
REPLACES = re.compile(r"\.replace\(|\bre\.sub\(")
WRITES = re.compile(r"\.write\(|write_text\(")
CHECKS = re.compile(r"\bassert\b|\.count\(|\.index\(|\bin s\b|re\.subn\(|sys\.exit|\braise\b")
OURS = re.compile(r"['\"/](?:libs|renderer|runtime|hrhost|games|ounce|tools|docs)/[\w./-]+")


def unchecked(command):
    for m in SCRIPT.finditer(command):
        text = m.group("doc") or m.group("arg") or ""
        if REPLACES.search(text) and WRITES.search(text) and OURS.search(text) and not CHECKS.search(text):
            return True
    return False


def main():
    try:
        command = json.load(sys.stdin)["tool_input"]["command"]
    except (ValueError, KeyError, TypeError):
        return
    if isinstance(command, str) and unchecked(command):
        json.dump({"hookSpecificOutput": {"hookEventName": "PreToolUse", "permissionDecision": "deny",
                                          "permissionDecisionReason": REASON}}, sys.stdout)


if __name__ == "__main__":
    main()
