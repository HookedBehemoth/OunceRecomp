"""Claude Code's PostToolUse and SessionStart hook: warns when much of the memory is held by files in /tmp
(docs/agents.md). Only where /tmp is a tmpfs, whose files are memory. It deletes nothing.
"""

import json
import os
import sys
import time

TMP = "/tmp"
LIMIT = 3 << 30        # bytes in /tmp before it warns
EVERY = 600            # seconds between two warnings
LISTED = 512 << 20     # entries smaller than this are not named


def is_tmpfs(path):
    try:
        with open("/proc/mounts") as f:
            return any(m[1] == path and m[2] == "tmpfs" for m in map(str.split, f))
    except OSError:
        return False


def sizes(top):
    """The size of each folder of this user's under top, two folders deep and more: {path: bytes}"""
    total = {}
    for folder, folders, files in os.walk(top, onerror=lambda e: None):
        size = 0
        for name in files:
            try:
                st = os.lstat(os.path.join(folder, name))
            except OSError:
                continue
            if st.st_uid == os.getuid():
                size += st.st_blocks * 512
        while size and len(folder) > len(top):
            total[folder] = total.get(folder, 0) + size
            folder = os.path.dirname(folder)
    return total


def largest(top):
    """The largest folders, each the deepest that still holds nearly all of its parent's size"""
    total = sizes(top)
    big = {p: n for p, n in total.items() if n >= LISTED}
    deepest = [p for p in big if not any(os.path.dirname(q) == p and n > 0.9 * big[p] for q, n in big.items())]
    named = [p for p in deepest if not any(q != p and p.startswith(q + "/") for q in deepest)]
    return sorted(((big[p], p) for p in named), reverse=True)[:5]


def due(now):
    stamp = os.path.join(os.environ.get("XDG_RUNTIME_DIR", TMP), "claude-tmp-warning")
    try:
        if now - os.stat(stamp).st_mtime < EVERY:
            return False
    except OSError:
        pass
    with open(stamp, "w"):
        pass
    return True


def main():
    try:
        event = json.load(sys.stdin).get("hook_event_name", "PostToolUse")
    except (ValueError, AttributeError):
        return
    fs = os.statvfs(TMP)
    used = (fs.f_blocks - fs.f_bfree) * fs.f_frsize
    if used < LIMIT or not is_tmpfs(TMP) or not due(time.time()):
        return
    names = "".join(f"\n- {n / 2**30:.1f} GB {p}" for n, p in largest(TMP))
    text = (f"/tmp holds {used / 2**30:.1f} GB, and it is memory on this PC, so builds and game runs may run out of it. "
            f"Delete what you made there and no longer need; move what you still need to disk (docs/agents.md, Rules). "
            f"Leave what is not yours and tell the user.{names}")
    json.dump({"hookSpecificOutput": {"hookEventName": event, "additionalContext": text}}, sys.stdout)


if __name__ == "__main__":
    main()
