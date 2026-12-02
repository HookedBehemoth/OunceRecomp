# OunceRecomp documentation

This page lists the documentation pages, grouped by what you want to do. Start with the development guide if you are
new to the code.

## Get started

- [Development guide](development.md): install, configure, build and run, and where things go.
- [Windows](windows.md): building and running on Windows, and what differs there (the OS layer, the claims' regions).
- [Rules for agents](agents.md): `--exclusive`, one build or game run at a time, and landing a branch.
- [Design](design.md): how the parts fit, and the rules every change keeps.

## Test and debug

- [Test OunceRecomp](testing.md): the game-free checks, headless runs (`ounce run --headless`), the smoke test
  (`ounce test`), benchmarks, recordings and profiles.
- [Continuous integration](ci.md): the GitHub workflows, their caches, the lift profile (`ounce tool lift-stats`)
  and how to set it up.
- [Settings](switches.md): how settings are given and kept, the common ones, debug aids, and the log format.
- [Reverse engineering](reverse-engineering.md): reading the game's code and files, and labeling functions.

## The lifter

- [The lifter](lifter.md): what it does and how its parts fit.
- [What the lifter emits](lifter-output.md): the code a guest instruction becomes.
- [Write a patch](patches.md): run host code at a guest instruction or replace a function.
- [Build and iterate on the lifter](lifter-build.md): lift or build, caching, inspection and checks.
- [Pessimizations and constraints](lifter-costs.md): known costs and the rules that keep the output correct.
- [Open lifter work](lifter-open-work.md): the queue of output improvements.

## The renderer

- [Renderer docs](direct/README.md): the direct back end and what we know about the game's GPU work.
- [Direct back end plan](direct-backend-plan.md): the rules every renderer change keeps, and its open work.

- [libs reference](../libs/docs/README.md): the engine code we have rebuilt, one page per part.
- [Graphics docs](graphics/README.md): engine code not in libs yet, captures and open questions.

## Records and guides

- [Parked patches](parked-patches.md): removed features, with what you need to rebuild them.
- [Player builder notes](builder-notes.md): what a new player-facing builder needs.
- [The player builder](builder-plan.md): `ounce`'s player build, the dump to a portable game folder in one process.
- [Using a save from an emulator](saves.md): moving saves between OunceRecomp and emulators.

## Inventory

Temporary: the list for the documentation overhaul. Delete it when the overhaul is done. "refs" counts the files that
name the page: source files and labels, game patches (they cannot change, so a page they name keeps its path), and
other pages (by file name).

- `.claude/skills/re/SKILL.md` (3.1 KB; refs: 1 docs): how agents use the RE tool. **keep**: a tool needs it.
- `docs/README.md` (15.5 KB; refs: index only): index of the docs. **keep**: entry point.
- `docs/agents.md` (1.9 KB; refs: 3 docs): rules for agents. **keep**: rules in use.
- `docs/builder-notes.md` (3.4 KB; refs: 2 docs): starting notes for a player builder. **fold into docs/builder-plan.md**: says no builder exists; one does.
- `docs/builder-plan.md` (36.0 KB; refs: 3 code, 5 docs): plan of the player builder. **trim**: the plan is mostly done.
- `docs/ci.md` (7.2 KB; refs: 1 docs): GitHub workflows. **keep**: no other source.
- `docs/design.md` (6.3 KB; refs: 2 docs): design rules. **keep**: short, stable.
- `docs/development.md` (8.1 KB; refs: 1 code, 6 docs): build and run guide. **keep**: entry point.
- `docs/direct-backend-plan.md` (7.5 KB; refs: 4 code, 1 patch, 7 docs): Vulkan back end rules and open work. **trim**: finished items.
- `docs/direct/README.md` (2.6 KB; refs: index only): index. **keep**: index.
- `docs/direct/architecture.md` (10.7 KB; refs: 2 code, 7 docs): NVN commands to Vulkan. **keep**: host design.
- `docs/direct/boot-to-main-loop.md` (3.8 KB; refs: 1 code, 3 docs): boot path. **keep**: game facts.
- `docs/direct/converters.md` (3.6 KB; refs: 5 docs): prepared textures. **keep**: build step.
- `docs/direct/engine-classes.md` (16.2 KB; refs: 3 code, 1 patch, 4 docs): pool patches by engine class. **trim**: describes the deleted claims design; keep class facts.
- `docs/direct/frame-loop.md` (5.3 KB; refs: 1 code, 2 patch, 8 docs): CPU frame. **keep**: game facts.
- `docs/direct/havok.md` (2.0 KB; refs: 1 code, 3 docs): physics kernels. **keep**: game facts.
- `docs/direct/jobs.md` (5.8 KB; refs: 2 code, 4 patch, 5 docs): render jobs to command buffers. **keep**: patches name it.
- `docs/direct/movie-player.md` (2.7 KB; refs: 1 code, 1 patch, 5 docs): movie playback. **keep**: patches name it.
- `docs/direct/pool-claims.md` (31.3 KB; refs: 1 code, 1 patch, 6 docs): old memory claims. **trim**: marked superseded; a patch names it, so leave a short file.
- `docs/direct/pool-users.md` (18.1 KB; refs: 2 code, 2 patch, 4 docs): gsys object blocks and their users. **trim**: keep the block facts, drop the claims.
- `docs/direct/render-targets.md` (8.5 KB; refs: 2 code, 7 docs): render target sizes. **keep**: game facts.
- `docs/direct/shader-contract.md` (9.8 KB; refs: 7 code, 4 docs): shader inputs. **keep**: host design.
- `docs/direct/shader-costs.md` (4.6 KB; refs: 2 code, 4 docs): shader measuring tools. **keep**: tools.
- `docs/direct/spv-late.md` (4.0 KB; refs: 4 code, 3 docs): a shader pass. **keep**: code names it.
- `docs/direct/task-mesh.md` (3.4 KB; refs: 3 code, 1 patch, 6 docs): task and mesh programs. **keep**: patches name it.
- `docs/direct/terrain-texels.md` (4.2 KB; refs: 3 code, 1 patch, 6 docs): texels outside the store. **keep**: patches name it.
- `docs/direct/texture-streaming.md` (6.5 KB; refs: 4 code, 2 patch, 8 docs): texture loading. **keep**: patches name it.
- `docs/direct/transient-pool.md` (5.7 KB; refs: 7 code, 1 patch, 6 docs): shared target memory. **keep**: patches name it.
- `docs/direct/uniform-rings.md` (11.2 KB; refs: 2 code, 4 docs): uniform data path. **trim**: step history.
- `docs/graphics/README.md` (2.3 KB; refs: index only): index and early plan. **trim**: index only.
- `docs/graphics/ambient-probe.md` (8.9 KB; refs: 3 code, 6 docs): sky light and cube probes. **fold into libs/docs/gsys-lights.md**: keep unported part.
- `docs/graphics/aot.md` (1.9 KB; refs: 2 docs): patch needs. **delete**: early plan; superseded by libs.
- `docs/graphics/architecture.md` (5.4 KB; refs: 7 docs): early seam plan. **trim**: keep the call counts.
- `docs/graphics/blocks-camera.md` (20.7 KB; refs: 4 code, 6 docs): camera and shape blocks. **fold into libs/docs/gsys-models.md**: most writers are in libs.
- `docs/graphics/blocks-environment.md` (35.1 KB; refs: 3 code, 11 docs): environment block. **fold into libs/docs/gsys-environment.md**: UpdateSceneEnv holds most of it.
- `docs/graphics/fluid.md` (24.6 KB; refs: 3 code, 2 patch, 8 docs): fluid fog. **trim**: game code not in libs.
- `docs/graphics/fog.md` (19.7 KB; refs: 3 code, 10 docs): volume fog. **fold into libs/docs/gsys-environment.md**: update is in libs; keep draws.
- `docs/graphics/foliage.md` (31.0 KB; refs: 6 code, 1 patch, 9 docs): foliage. **fold into libs/docs/gsys-foliage.md**: cull and draw lists are in libs.
- `docs/graphics/frame-passes.md` (20.8 KB; refs: 1 code, 11 docs): frame structure, missing passes. **fold into libs/docs/gsys-frame.md**: keep pass keys and open list.
- `docs/graphics/frame.md` (2.2 KB; refs: 7 docs): early submit plan. **delete**: covered by docs/direct.
- `docs/graphics/hr-in-process.md` (9.4 KB; refs: 4 code, 2 patch, 2 docs): hr inside the game. **keep**: patches name it.
- `docs/graphics/injection.md` (0.1 KB; refs: 8 code, 1 patch, 2 docs): pointer. **keep**: a patch names it.
- `docs/graphics/light-probes.md` (23.0 KB; refs: 2 code, 1 patch, 9 docs): baked probes. **fold into libs/docs/gsys-lights.md**: check each item in libs first.
- `docs/graphics/lights.md` (11.8 KB; refs: 2 code, 10 docs): lights and clusters. **fold into libs/docs/gsys-lights.md**: cluster code is in libs.
- `docs/graphics/memory.md` (21.2 KB; refs: 6 code, 1 patch, 11 docs): memory plan. **trim**: a patch names it; plan text done.
- `docs/graphics/meshlets.md` (1.9 KB; refs: 1 code, 3 docs): meshlet models. **keep**: short, game facts.
- `docs/graphics/migration.md` (5.6 KB; refs: 3 docs): stage plan. **delete**: finished plan.
- `docs/graphics/open-work.md` (11.2 KB; refs: 1 code, 4 docs): visible differences. **trim**: the LOD part is in libs.
- `docs/graphics/palette-chain.md` (16.9 KB; refs: 3 code, 7 docs): palette and exposure. **fold into libs/docs/gsys-environment.md**: partly in libs.
- `docs/graphics/pass-manifest.md` (26.0 KB; refs: 3 code, 4 docs): programs joined to a frame. **trim**: run log parts.
- `docs/graphics/post-chain.md` (8.5 KB; refs: 2 code, 6 docs): post passes not in libs. **done (pilot)**.
- `docs/graphics/pre-actor.md` (40.9 KB; refs: 1 code, 9 docs): pre-actor drawing. **fold into libs/docs/game.md**: later: porting agents edit it.
- `docs/graphics/program-selection.md` (6.3 KB; refs: 3 code, 1 docs): program choice. **fold into libs/docs/gsys-models.md**: options code is in libs.
- `docs/graphics/progress.md` (16.2 KB; refs: 4 docs): stage log. **delete**: history; move open items to open-work.md.
- `docs/graphics/responsibility.md` (19.5 KB; refs: 6 docs): who owns which part. **trim**: user decisions stay.
- `docs/graphics/run-requests.md` (20.9 KB; refs: 1 code, 1 patch, 7 docs): open game runs. **trim**: drop answered ones; patch names it.
- `docs/graphics/scene.md` (2.7 KB; refs: 3 docs): early plan. **delete**: overtaken by hr.
- `docs/graphics/scoreboard.md` (31.0 KB; refs: 2 code, 2 docs): generated scores. **keep**: generated file.
- `docs/graphics/seam/README.md` (14.0 KB; refs: index only): seam index, class table. **trim**: counts and tables to references.
- `docs/graphics/seam/answers.md` (17.1 KB; refs: 7 docs): what game reads back. **keep**: game facts.
- `docs/graphics/seam/camera.md` (4.6 KB; refs: 8 docs): game cameras. **fold into libs/docs/gsys-frame.md**: view code is in libs.
- `docs/graphics/seam/effects.md` (17.4 KB; refs: 5 docs): effects seam. **trim**: points to vfx.md.
- `docs/graphics/seam/environment-and-lights.md` (21.4 KB; refs: 8 docs): env inputs. **fold into libs/docs/gsys-environment.md**: keep game side.
- `docs/graphics/seam/foliage-and-terrain.md` (14.0 KB; refs: 5 docs): two modules. **fold into libs/docs/gsys-foliage.md**: and tera.md.
- `docs/graphics/seam/inputs.md` (6.8 KB; refs: 10 docs): inputs by game source. **keep**: short.
- `docs/graphics/seam/models.md` (37.3 KB; refs: 8 docs): model interface. **fold into libs/docs/gsys-models.md**: keep game side.
- `docs/graphics/seam/presenting.md` (9.0 KB; refs: 5 docs): layers and UI. **keep**: not in libs.
- `docs/graphics/seam/retiring-the-engine-frame.md` (12.6 KB; refs: 5 docs): stopping the frame. **keep**: not in libs.
- `docs/graphics/seam/takeover.md` (51.6 KB; refs: 3 code, 3 docs): takeover plan and status. **trim**: later: porting agents edit it.
- `docs/graphics/shadows.md` (17.2 KB; refs: 3 code, 13 docs): shadow facts not in libs. **done (pilot)**.
- `docs/graphics/sharcb.md` (2.1 KB; refs: 2 code, 1 docs): shader archive format. **keep**: file format.
- `docs/graphics/sky.md` (14.3 KB; refs: 3 code, 2 docs): sky. **fold into libs/docs/gsys-environment.md**: atmosphere is in libs.
- `docs/graphics/state-audit.md` (27.0 KB; refs: 1 code, 2 docs): fixed state compare. **trim**: answered items go.
- `docs/graphics/terrain.md` (19.9 KB; refs: 4 code, 1 patch, 8 docs): terrain. **fold into libs/docs/tera.md**: node, view, height code is in libs.
- `docs/graphics/texture-fallback.md` (6.8 KB; refs: 2 code, 2 docs): missing textures. **keep**: not in libs.
- `docs/graphics/textures.md` (1.9 KB; refs: 3 docs): early plan. **delete**: plan done.
- `docs/graphics/ui.md` (2.5 KB; refs: 1 code, 2 docs): UI plan. **keep**: short.
- `docs/graphics/vfx-handover.md` (10.1 KB; refs: 2 docs): retired port notes. **fold into libs/docs/vfx.md**: handover of finished work.
- `docs/graphics/vfx-sim.md` (37.3 KB; refs: 4 code, 1 patch, 9 docs): emitters not in the zoo. **fold into libs/docs/vfx.md**: calc is in libs.
- `docs/graphics/vfx.md` (39.3 KB; refs: 3 code, 1 patch, 9 docs): effects. **fold into libs/docs/vfx.md**: renderer is in libs.
- `docs/graphics/water.md` (22.6 KB; refs: 1 code, 8 docs): water. **fold into libs/docs/gsys-water.md**: sim is partly in libs.
- `docs/graphics/zoo-inputs.md` (88.8 KB; refs: 4 code, 1 patch, 11 docs): register of stand-in values. **trim**: long rows; ids must stay.
- `docs/graphics/zoo.md` (21.7 KB; refs: 3 code, 2 docs): the zoo program. **trim**: how-to only.
- `docs/lifter-build.md` (4.0 KB; refs: 6 docs): lifter iteration. **keep**: guide.
- `docs/lifter-costs.md` (6.8 KB; refs: 4 docs): lifter costs. **keep**: rules.
- `docs/lifter-open-work.md` (7.0 KB; refs: 3 docs): lifter queue. **keep**: open work.
- `docs/lifter-output.md` (10.4 KB; refs: 5 code, 5 docs): emitted code. **keep**: reference.
- `docs/lifter.md` (6.4 KB; refs: 5 code, 8 docs): lifter overview. **keep**: reference.
- `docs/parked-patches.md` (12.6 KB; refs: 1 code, 4 docs): removed features. **keep**: rebuild notes.
- `docs/patches.md` (13.8 KB; refs: 1 code, 1 patch, 10 docs): patch guide. **keep**: guide.
- `docs/reverse-engineering.md` (2.8 KB; refs: 3 code, 2 docs): RE guide. **keep**: guide.
- `docs/saves.md` (8.1 KB; refs: 1 code, 1 docs): save transfer. **keep**: player guide.
- `docs/switches.md` (10.3 KB; refs: 1 code, 3 docs): settings. **keep**: guide.
- `docs/testing.md` (14.4 KB; refs: 1 code, 8 docs): testing guide. **keep**: guide.
- `docs/windows.md` (4.5 KB; refs: 4 docs): Windows. **keep**: guide.
- `hr/port/README.md` (89.6 KB; refs: 1 code): engine functions and their ports. **trim**: later: porting agents edit it.
- `hr/port/foliage/README.md` (13.9 KB; refs: 2 code, 1 patch): verification notes of old ports. **delete**: code moved to libs; move open items to gsys-foliage.md and check the patch that names it.
- `hr/port/terrain/README.md` (10.1 KB; refs: 1 code): terrain facts. **fold into libs/docs/tera.md**: a patch names it, so keep a short file.
- `hr/port/tests/README.md` (151.0 KB; refs: 1 code): test notes. **trim**: later: notes go to each test.
- `libs/README.md` (2.3 KB; refs: index only): libs rules and build. **keep**: points to libs/docs.
- `libs/docs/README.md` (1.9 KB; refs: index only): libs reference index. **new**.
- `libs/docs/gsys-culling.md` (3.9 KB; refs: 9 code, 7 docs): libs reference. **new**.
- `libs/docs/gsys-post.md` (2.3 KB; refs: 2 docs): libs reference. **new**.
- `libs/docs/gsys-shadows.md` (8.5 KB; refs: 6 code, 4 docs): libs reference. **new**.
- `ounce/lift/EXPORT.md` (9.7 KB; refs: 1 code, 1 docs): exporter notes. **keep**: lifter input formats.
- `ounce/lift/GOLDEN-CHANGES.md` (18.7 KB; refs: 1 code, 1 docs): accepted output changes. **keep**: record in use.
- `readme.md` (5.6 KB; refs: 2 docs): project page. **keep**: front page.
- `runtime/PROVENANCE.md` (2.1 KB; refs: 2 docs): origin of the runtime. **keep**: licence facts.
- `tools/dump/README.md` (3.9 KB; refs: index only): dump tools. **keep**: guide.
- `tools/prompts/prompt_faces/README.md` (3.5 KB; refs: 2 code): button pictures. **keep**: guide.
- `tools/re/README.md` (2.4 KB; refs: index only): RE tool. **keep**: guide.
