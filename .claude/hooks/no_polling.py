"""Claude Code's PreToolUse hook on Bash: refuses commands that sleep or poll to wait for something (docs/agents.md).

It reads the call as JSON on stdin and answers a refusal as JSON on stdout; no answer lets the command run.
"""

import json
import re
import sys

REASON = (
    "Don't wait by sleeping or polling. Start the long command itself with run_in_background: true; the harness "
    "notifies you when it exits. Until then do other work or end your turn. To wait for an event that is not a "
    "command's exit, use the Monitor tool."
)

# where a shell command can start: a line, after an operator or a keyword, or a string given to `sh -c`
START = r"""(?:^|[;&|({`]|\b(?:do|then|else|while|until|if|time|exec)\s|\s-l?c\s*["'])\s*(?:timeout\s+\S+\s+)?"""
SLEEP = re.compile(START + r"""sleep\s+["']?([\d.]+|\$)([smhd]?)""", re.M)
LOOP = re.compile(START + r"(?:while|until|for)\s", re.M)
FOLLOW = re.compile(START + r"tail\s(?:[^;&|\n]*\s)?(?:--pid|--follow|-\w*[fF]\b)", re.M)
HEREDOC = re.compile(r"<<-?\s*(['\"]?)(\w+)\1([^\n]*)\n.*?^\s*\2\s*$", re.M | re.S)
# a pause this short (seconds) outside a loop is no wait
SHORT = 1.0


def polls(command):
    # (a heredoc's text is a file's or a message's, not run here)
    command = HEREDOC.sub(lambda m: m.group(3), command)
    if FOLLOW.search(command):
        return True
    in_loop = LOOP.search(command) is not None
    for m in SLEEP.finditer(command):
        value, unit = m.groups()
        if in_loop or value == "$" or unit in ("m", "h", "d") or float(value.strip(".") or 0) > SHORT:
            return True
    return False


def main():
    try:
        call = json.load(sys.stdin)
        # (Monitor's commands come here too: watching is what they are for)
        if call.get("tool_name", "Bash") != "Bash":
            return
        command = call["tool_input"]["command"]
    except (ValueError, KeyError, TypeError, AttributeError):
        return
    if polls(command):
        json.dump({"hookSpecificOutput": {"hookEventName": "PreToolUse", "permissionDecision": "deny",
                                          "permissionDecisionReason": REASON}}, sys.stdout)


if __name__ == "__main__":
    main()
