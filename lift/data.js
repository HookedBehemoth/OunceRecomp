window.BENCHMARK_DATA = {
  "lastUpdate": 1795288631784,
  "repoUrl": "https://github.com/HookedBehemoth/OunceRecomp",
  "entries": {
    "lift oot": [
      {
        "commit": {
          "author": {
            "email": "luis@scheurenbrand.me",
            "name": "HookedBehemoth",
            "username": "HookedBehemoth"
          },
          "committer": {
            "email": "luis@scheurenbrand.me",
            "name": "HookedBehemoth",
            "username": "HookedBehemoth"
          },
          "distinct": true,
          "id": "a95921c19f579b60f216bf9e4ae86070a1116fb7",
          "message": "ci: gh-pages holds only the lift charts (lift/data.js, lift/index.html, .nojekyll) in a history of its own: github-action-benchmark had made the missing branch from the checked-out commit, the whole repository. lift-history makes a branch holding anything else again as one commit of those files, the charts' data kept, before it adds the numbers\n\nCo-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_014NsvxGVC4JxyJvKExGrCh4",
          "timestamp": "2026-11-19T17:53:07+01:00",
          "tree_id": "bd07ebd77e38b29bd47900cea4142d5abf3318a8",
          "url": "https://github.com/HookedBehemoth/OunceRecomp/commit/a95921c19f579b60f216bf9e4ae86070a1116fb7"
        },
        "date": 1795108259542,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "compile.sum_s",
            "value": 2285.969,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "functions.found",
            "value": 294504,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "functions.lifted",
            "value": 294504,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "functions.skipped",
            "value": 0,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.cpu_s",
            "value": 73.68,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.discovery_s",
            "value": 0.817,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.image_s",
            "value": 0.438,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.partitions_s",
            "value": 13.12,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.plan_s",
            "value": 0.61,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.summaries_s",
            "value": 5.231,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.wall_s",
            "value": 20.944,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects",
            "value": 154,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects.bytes",
            "value": 306715216,
            "unit": "bytes",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects.cold_bytes",
            "value": 297002536,
            "unit": "bytes",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects.hot_bytes",
            "value": 9712680,
            "unit": "bytes",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "partitions",
            "value": 147,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "total.cpu_s",
            "value": 2239.12,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "total.peak_mb",
            "value": 4034.898,
            "unit": "MB",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "total.wall_s",
            "value": 584.277,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "luis@scheurenbrand.me",
            "name": "HookedBehemoth",
            "username": "HookedBehemoth"
          },
          "committer": {
            "email": "luis@scheurenbrand.me",
            "name": "HookedBehemoth",
            "username": "HookedBehemoth"
          },
          "distinct": true,
          "id": "3de2091a21d362099af5f1bae0ebcae8f5257ba0",
          "message": "culling lists: object a's resets are buffer clears recorded at the culling pass, before its work, and the CPU stores and fills go. pass_vegetation_compute's compute (frame_compute_list_begin's list, the culling calls cull_pass_calls_a, cull_pass_vegetation, cull_pass_calls_c) is the only GPU work that writes object a's lists and headers (CU_STORAGE_WRITTEN in a run); a row after frame_compute_list_begin (0x80291310, its command buffer at sp + 0xe8) and one on the other path (0x802917c0, x19's) record nvnCommandBufferClearBuffer of every copy a flip made current since the pass last ran: counts 0, the set count as it was at the flip, mesh records {0, 1, 1, w3}, dispatch records {0, 1, 1, 0}. cull_gpu_lists_reset's host code flips and reads the copied-out records only; a copy no pass reset since it was last current reads 0 (host state), no guest store. game_indirect_mesh_draw and its runtime hook go: the culling records get y = z at the pass, and actor_records_read_b's CPU records {0, n, n, 0} get 1 where n = 0 at a row after its stores. Object b's gather lists stay on fills after actor_records_read_a's zeroes: render-job mesh draws write two of them and their order against the culling pass is not established; the patch model cannot remove the game's stores. Kokiri bridge (outdoor, frame_rate 60): counts as before (op 3 6068 vs 6076, op 8 874 vs 873, no zeros, no doubling, 41 indirect mesh draws a frame); with the job sync fix before it, 0 one-present vegetation glitches in 40 s (before the fix the in-pass resets showed the race as pale ivy instead of missing ivy). ounce test oot PASS\n\nCo-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>",
          "timestamp": "2026-11-20T19:54:49+01:00",
          "tree_id": "db15de27772641a3477c9566d3f85a23f9f191f6",
          "url": "https://github.com/HookedBehemoth/OunceRecomp/commit/3de2091a21d362099af5f1bae0ebcae8f5257ba0"
        },
        "date": 1795202391356,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "compile.sum_s",
            "value": 2277.532,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "functions.found",
            "value": 294481,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "functions.lifted",
            "value": 294481,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "functions.skipped",
            "value": 0,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.cpu_s",
            "value": 74.21,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.discovery_s",
            "value": 0.829,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.image_s",
            "value": 0.441,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.partitions_s",
            "value": 13.215,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.plan_s",
            "value": 0.697,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.summaries_s",
            "value": 5.208,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.wall_s",
            "value": 21.1,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects",
            "value": 154,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects.bytes",
            "value": 306732720,
            "unit": "bytes",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects.cold_bytes",
            "value": 297018024,
            "unit": "bytes",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects.hot_bytes",
            "value": 9714696,
            "unit": "bytes",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "partitions",
            "value": 147,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "total.cpu_s",
            "value": 2237.3,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "total.peak_mb",
            "value": 4025.543,
            "unit": "MB",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "total.wall_s",
            "value": 583.068,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "luis.scheurenbrand@putzmeister.com",
            "name": "Luis Scheurenbrand",
            "username": "lscheurenbrand"
          },
          "committer": {
            "email": "luis.scheurenbrand@putzmeister.com",
            "name": "Luis Scheurenbrand",
            "username": "lscheurenbrand"
          },
          "distinct": true,
          "id": "7ef66dbacaf6259e31453a0d44b4c75df875973f",
          "message": "fix display init on wangblows",
          "timestamp": "2026-11-21T12:08:50+01:00",
          "tree_id": "e2f9727949ff7dceaa672bc3a0046670dad29fea",
          "url": "https://github.com/HookedBehemoth/OunceRecomp/commit/7ef66dbacaf6259e31453a0d44b4c75df875973f"
        },
        "date": 1795260178433,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "compile.sum_s",
            "value": 2536.399,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "functions.found",
            "value": 294481,
            "unit": "count",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "functions.lifted",
            "value": 294481,
            "unit": "count",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "functions.skipped",
            "value": 0,
            "unit": "count",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "lift.cpu_s",
            "value": 80.91,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "lift.discovery_s",
            "value": 0.966,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "lift.image_s",
            "value": 0.483,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "lift.partitions_s",
            "value": 13.622,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "lift.plan_s",
            "value": 0.948,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "lift.summaries_s",
            "value": 6.368,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "lift.wall_s",
            "value": 23.148,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "objects",
            "value": 154,
            "unit": "count",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "objects.bytes",
            "value": 306732720,
            "unit": "bytes",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "objects.cold_bytes",
            "value": 297018024,
            "unit": "bytes",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "objects.hot_bytes",
            "value": 9714696,
            "unit": "bytes",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "partitions",
            "value": 147,
            "unit": "count",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "total.cpu_s",
            "value": 2459.65,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "total.peak_mb",
            "value": 3947.555,
            "unit": "MB",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          },
          {
            "name": "total.wall_s",
            "value": 648.699,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 9V74 80-Core Processor"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "luis@scheurenbrand.me",
            "name": "HookedBehemoth",
            "username": "HookedBehemoth"
          },
          "committer": {
            "email": "luis@scheurenbrand.me",
            "name": "HookedBehemoth",
            "username": "HookedBehemoth"
          },
          "distinct": true,
          "id": "0f9b7f02bd411cd8e801bd5622284784d7608d7b",
          "message": "fix display init on wangblows",
          "timestamp": "2026-11-21T19:58:32+01:00",
          "tree_id": "948558a0c7e087694e27dc7de3bc436795d2c6fd",
          "url": "https://github.com/HookedBehemoth/OunceRecomp/commit/0f9b7f02bd411cd8e801bd5622284784d7608d7b"
        },
        "date": 1795288611562,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "compile.sum_s",
            "value": 3344.599,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "functions.found",
            "value": 294481,
            "unit": "count",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "functions.lifted",
            "value": 294481,
            "unit": "count",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "functions.skipped",
            "value": 0,
            "unit": "count",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "lift.cpu_s",
            "value": 100.42,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "lift.discovery_s",
            "value": 1.08,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "lift.image_s",
            "value": 0.597,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "lift.partitions_s",
            "value": 15.821,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "lift.plan_s",
            "value": 1.04,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "lift.summaries_s",
            "value": 9.081,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "lift.wall_s",
            "value": 28.558,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "objects",
            "value": 154,
            "unit": "count",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "objects.bytes",
            "value": 306731792,
            "unit": "bytes",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "objects.cold_bytes",
            "value": 297017064,
            "unit": "bytes",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "objects.hot_bytes",
            "value": 9714728,
            "unit": "bytes",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "partitions",
            "value": 147,
            "unit": "count",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "total.cpu_s",
            "value": 3276.62,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "total.peak_mb",
            "value": 4005.629,
            "unit": "MB",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          },
          {
            "name": "total.wall_s",
            "value": 856.958,
            "unit": "s",
            "extra": "4 jobs on AMD EPYC 7763 64-Core Processor"
          }
        ]
      }
    ],
    "lift dkb": [
      {
        "commit": {
          "author": {
            "email": "luis@scheurenbrand.me",
            "name": "HookedBehemoth",
            "username": "HookedBehemoth"
          },
          "committer": {
            "email": "luis@scheurenbrand.me",
            "name": "HookedBehemoth",
            "username": "HookedBehemoth"
          },
          "distinct": true,
          "id": "a95921c19f579b60f216bf9e4ae86070a1116fb7",
          "message": "ci: gh-pages holds only the lift charts (lift/data.js, lift/index.html, .nojekyll) in a history of its own: github-action-benchmark had made the missing branch from the checked-out commit, the whole repository. lift-history makes a branch holding anything else again as one commit of those files, the charts' data kept, before it adds the numbers\n\nCo-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_014NsvxGVC4JxyJvKExGrCh4",
          "timestamp": "2026-11-19T17:53:07+01:00",
          "tree_id": "bd07ebd77e38b29bd47900cea4142d5abf3318a8",
          "url": "https://github.com/HookedBehemoth/OunceRecomp/commit/a95921c19f579b60f216bf9e4ae86070a1116fb7"
        },
        "date": 1795108271415,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "compile.sum_s",
            "value": 1031.763,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "functions.found",
            "value": 188647,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "functions.lifted",
            "value": 188647,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "functions.skipped",
            "value": 0,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.cpu_s",
            "value": 37.07,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.discovery_s",
            "value": 0.538,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.image_s",
            "value": 0.254,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.partitions_s",
            "value": 6.337,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.plan_s",
            "value": 0.247,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.summaries_s",
            "value": 3.32,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.wall_s",
            "value": 11.099,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects",
            "value": 83,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects.bytes",
            "value": 171645304,
            "unit": "bytes",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects.cold_bytes",
            "value": 171645304,
            "unit": "bytes",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects.hot_bytes",
            "value": 0,
            "unit": "bytes",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "partitions",
            "value": 76,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "total.cpu_s",
            "value": 1036.6,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "total.peak_mb",
            "value": 3091.699,
            "unit": "MB",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "total.wall_s",
            "value": 267.526,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "luis@scheurenbrand.me",
            "name": "HookedBehemoth",
            "username": "HookedBehemoth"
          },
          "committer": {
            "email": "luis@scheurenbrand.me",
            "name": "HookedBehemoth",
            "username": "HookedBehemoth"
          },
          "distinct": true,
          "id": "3de2091a21d362099af5f1bae0ebcae8f5257ba0",
          "message": "culling lists: object a's resets are buffer clears recorded at the culling pass, before its work, and the CPU stores and fills go. pass_vegetation_compute's compute (frame_compute_list_begin's list, the culling calls cull_pass_calls_a, cull_pass_vegetation, cull_pass_calls_c) is the only GPU work that writes object a's lists and headers (CU_STORAGE_WRITTEN in a run); a row after frame_compute_list_begin (0x80291310, its command buffer at sp + 0xe8) and one on the other path (0x802917c0, x19's) record nvnCommandBufferClearBuffer of every copy a flip made current since the pass last ran: counts 0, the set count as it was at the flip, mesh records {0, 1, 1, w3}, dispatch records {0, 1, 1, 0}. cull_gpu_lists_reset's host code flips and reads the copied-out records only; a copy no pass reset since it was last current reads 0 (host state), no guest store. game_indirect_mesh_draw and its runtime hook go: the culling records get y = z at the pass, and actor_records_read_b's CPU records {0, n, n, 0} get 1 where n = 0 at a row after its stores. Object b's gather lists stay on fills after actor_records_read_a's zeroes: render-job mesh draws write two of them and their order against the culling pass is not established; the patch model cannot remove the game's stores. Kokiri bridge (outdoor, frame_rate 60): counts as before (op 3 6068 vs 6076, op 8 874 vs 873, no zeros, no doubling, 41 indirect mesh draws a frame); with the job sync fix before it, 0 one-present vegetation glitches in 40 s (before the fix the in-pass resets showed the race as pale ivy instead of missing ivy). ounce test oot PASS\n\nCo-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>",
          "timestamp": "2026-11-20T19:54:49+01:00",
          "tree_id": "db15de27772641a3477c9566d3f85a23f9f191f6",
          "url": "https://github.com/HookedBehemoth/OunceRecomp/commit/3de2091a21d362099af5f1bae0ebcae8f5257ba0"
        },
        "date": 1795202405231,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "compile.sum_s",
            "value": 1503.41,
            "unit": "s",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "functions.found",
            "value": 188621,
            "unit": "count",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "functions.lifted",
            "value": 188621,
            "unit": "count",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "functions.skipped",
            "value": 0,
            "unit": "count",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "lift.cpu_s",
            "value": 56.24,
            "unit": "s",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "lift.discovery_s",
            "value": 0.768,
            "unit": "s",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "lift.image_s",
            "value": 0.363,
            "unit": "s",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "lift.partitions_s",
            "value": 9.912,
            "unit": "s",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "lift.plan_s",
            "value": 0.397,
            "unit": "s",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "lift.summaries_s",
            "value": 4.105,
            "unit": "s",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "lift.wall_s",
            "value": 16.119,
            "unit": "s",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "objects",
            "value": 83,
            "unit": "count",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "objects.bytes",
            "value": 171640784,
            "unit": "bytes",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "objects.cold_bytes",
            "value": 171640784,
            "unit": "bytes",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "objects.hot_bytes",
            "value": 0,
            "unit": "bytes",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "partitions",
            "value": 76,
            "unit": "count",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "total.cpu_s",
            "value": 1505.93,
            "unit": "s",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "total.peak_mb",
            "value": 2947.723,
            "unit": "MB",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          },
          {
            "name": "total.wall_s",
            "value": 388.624,
            "unit": "s",
            "extra": "4 jobs on INTEL(R) XEON(R) PLATINUM 8573C"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "luis.scheurenbrand@putzmeister.com",
            "name": "Luis Scheurenbrand",
            "username": "lscheurenbrand"
          },
          "committer": {
            "email": "luis.scheurenbrand@putzmeister.com",
            "name": "Luis Scheurenbrand",
            "username": "lscheurenbrand"
          },
          "distinct": true,
          "id": "7ef66dbacaf6259e31453a0d44b4c75df875973f",
          "message": "fix display init on wangblows",
          "timestamp": "2026-11-21T12:08:50+01:00",
          "tree_id": "e2f9727949ff7dceaa672bc3a0046670dad29fea",
          "url": "https://github.com/HookedBehemoth/OunceRecomp/commit/7ef66dbacaf6259e31453a0d44b4c75df875973f"
        },
        "date": 1795260194046,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "compile.sum_s",
            "value": 1031.58,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "functions.found",
            "value": 188621,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "functions.lifted",
            "value": 188621,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "functions.skipped",
            "value": 0,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.cpu_s",
            "value": 35.21,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.discovery_s",
            "value": 0.527,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.image_s",
            "value": 0.263,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.partitions_s",
            "value": 5.815,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.plan_s",
            "value": 0.291,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.summaries_s",
            "value": 2.698,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.wall_s",
            "value": 9.996,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects",
            "value": 83,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects.bytes",
            "value": 171640784,
            "unit": "bytes",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects.cold_bytes",
            "value": 171640784,
            "unit": "bytes",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects.hot_bytes",
            "value": 0,
            "unit": "bytes",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "partitions",
            "value": 76,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "total.cpu_s",
            "value": 1034.15,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "total.peak_mb",
            "value": 3024.301,
            "unit": "MB",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "total.wall_s",
            "value": 265.526,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "luis@scheurenbrand.me",
            "name": "HookedBehemoth",
            "username": "HookedBehemoth"
          },
          "committer": {
            "email": "luis@scheurenbrand.me",
            "name": "HookedBehemoth",
            "username": "HookedBehemoth"
          },
          "distinct": true,
          "id": "0f9b7f02bd411cd8e801bd5622284784d7608d7b",
          "message": "fix display init on wangblows",
          "timestamp": "2026-11-21T19:58:32+01:00",
          "tree_id": "948558a0c7e087694e27dc7de3bc436795d2c6fd",
          "url": "https://github.com/HookedBehemoth/OunceRecomp/commit/0f9b7f02bd411cd8e801bd5622284784d7608d7b"
        },
        "date": 1795288631072,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "compile.sum_s",
            "value": 1061.26,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "functions.found",
            "value": 188619,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "functions.lifted",
            "value": 188619,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "functions.skipped",
            "value": 0,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.cpu_s",
            "value": 36.77,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.discovery_s",
            "value": 0.569,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.image_s",
            "value": 0.26,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.partitions_s",
            "value": 6.658,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.plan_s",
            "value": 0.284,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.summaries_s",
            "value": 2.732,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "lift.wall_s",
            "value": 10.906,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects",
            "value": 83,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects.bytes",
            "value": 171639920,
            "unit": "bytes",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects.cold_bytes",
            "value": 171639920,
            "unit": "bytes",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "objects.hot_bytes",
            "value": 0,
            "unit": "bytes",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "partitions",
            "value": 76,
            "unit": "count",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "total.cpu_s",
            "value": 1063.82,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "total.peak_mb",
            "value": 2996.805,
            "unit": "MB",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          },
          {
            "name": "total.wall_s",
            "value": 273.578,
            "unit": "s",
            "extra": "4 jobs on Intel(R) Xeon(R) 6975P-C"
          }
        ]
      }
    ]
  }
}