# Reverse engineering

Everything these tools read or write comes from your dump and stays on your PC.

- **A function:** `tools/re/re --game oot dec <fn>` ([tools/re](../tools/re/README.md)); its lifted output: `ounce-lift dump`
  ([lifter-build.md](lifter-build.md#inspect-a-function)); a patch site: `ounce-lift site` ([patches.md](patches.md)).
- **The game's files:** [tools/dump](../tools/dump/README.md).
- **Modules and exported symbols:** `work/<game>/lift/image/image.json`. The main module is loaded at `0x80020000`.
- **The function an address lies in:** `nm -n "work/<game>/game/<exe>"`.

## Label a function

`games/oot/labels.txt` names the functions we understand; the build renames their symbols to `<name>.f_<address>`, so
profiles, backtraces and debuggers show it, and every tool takes the names (`re`, `ounce twin --only`, ...). A function that libs or hrhost
declares has the declaration's C++ name there (`agl::DrawHolder::SetRecordingMode`; quote one with parameters in a shell). Any other gets a
label, which costs no rebuild, whenever an analysis identifies it:

- A label is our description, not the game's or the SDK's name, and never C++ mangling. Use lower case, digits and
  underscores, with a subsystem prefix first; the file's header lists the prefixes. Each label is unique.
- A label says what is known and no more. When a role is all you know, say the role (`agl::DepthBufferEx::ReadDepthGrid`,
  `_caller`). Mark a doubt, or notes that disagree, with `# ?`.
- The address must be a function's entry in this lift. A mid-function site names the function that contains it, with
  the site in the note.
- A note is optional and a few words: what the label cannot say (arguments, a side effect, "never runs"). No file, no
  offsets, no name of ours. Porting a function ends its note.
- A label that turns out wrong is renamed at once, in the code that uses it too.

Check the list with `python -I tools/re/labels.py --game games/oot check`.
