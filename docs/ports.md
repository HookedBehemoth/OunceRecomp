# The ports map, the vtable checks and coverage

`work/oot/ports.tsv`, made by every build and never committed, has a row per game function and the libs function that ports
it. `games/oot/vtable_facts.tsv`, committed, has what the image proves about the vtables of the classes libs mirrors.
`ounce lint` checks both (`ounce/builder/src/lint/`).

## The ports map

A `GUEST_REPLACE`, a `GUEST_HOOK` and a `GUEST_VIRTUAL_DEFAULT`'s port are in the map by themselves. Any other port is found by a
citation, as `f_<address>` or by its name in `labels.txt`, in a comment beside its declaration:

~~~cpp
bool Init(const char* pName) override;   // f_8087fec0
s32 GetPriority() const;                 // the modules' order: smaller first (f_8124df90)
/// f_81299720: the frame's vertices
void CalcVertices();
/// The holder's job ends (frame_list_end_submit)
void End(DrawHolder& holder);
~~~

The comment begins with the citations or ends with them in parentheses. `f_x's` and a citation mid-sentence or in a body are
mentions, not ports. An `f_<address>` that is no function's entry fails the lint (`[ports-entry]`): an address inside a function
names the function, data is `g_<address>`.

## The vtables

After a change of `games/oot/vtables.txt`, run `python3 -I tools/boundary/vtables.py --write` (it needs the game's image). A
`[class-size]` error is a class whose asserted size is not what the game allocates: fix the class. An allocation through a heap's
virtual function is not read, so many vtables have no size. `tools/boundary/known_sizes.tsv` has the mismatches not fixed yet.

## Coverage

Which ports the smoke tests run, and which of those a twin run compared with the game's body:

~~~sh
ounce build oot --coverage        # into work/oot-coverage/, beside the normal build
ounce coverage oot                # every test, or --name T; --no-run reports on the last runs again
~~~

`work/oot-coverage/coverage.txt` is the summary, `coverage.tsv` has a row a port with `linked`, `tests` and `twin`:

| Class | Means |
|---|---|
| run by a test | `tests` names them |
| never run | the executable has its body, and no test calls it |
| not in the build | nothing the link keeps calls it: the game never runs it, whatever the tests do |
| twin `not sampled` | a replaced function no twin run called |
| twin `-` | a cited port with no entry of its own: compared only as part of a replaced function that calls it |

Overloads are one name, so one that ran counts for all. A run that crashed is named in the summary: its coverage stops
short.
