# Reverse engineering

Everything these tools read or write comes from your dump and stays on your PC.

- **A function:** `tools/re/re --game oot dec <fn>` ([tools/re](../tools/re/README.md)); its lifted output: `ounce-lift dump`
  ([lifter-build.md](lifter-build.md#inspect-a-function)); a patch site: `ounce-lift site` ([patches.md](patches.md)).
- **The game's files:** [tools/dump](../tools/dump/README.md).
- **Modules and exported symbols:** `work/<game>/lift/image/image.json`. The main module is loaded at `0x80020000`.
- **The function an address lies in:** `nm -n "work/<game>/game/<exe>"`.

## Label a function

`games/oot/labels.txt` gives the functions we understand a label; the build renames their symbols to `<label>.f_<address>`, so
profiles, backtraces and debuggers show it. A label costs no rebuild. Add one whenever an analysis identifies a function:

- A label is our description, not the game's or the SDK's name, and never C++ mangling. Use lower case, digits and
  underscores, with a subsystem prefix first; the file's header lists the prefixes. Each label is unique.
- A label says what the note says and no more. When a role is all you know, say the role (`report_reader_b`,
  `_caller`). Mark a doubt, or notes that disagree, with `# ?`.
- The address must be a function's entry in this lift. A mid-function site names the function that contains it, with
  the site in the note.
- End each entry with `# <file>[ section]: what`, naming the place that documents it.

Check the list with `python -I tools/re/labels.py --game games/oot check`.
