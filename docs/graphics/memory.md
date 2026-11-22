# GPU memory and buffers

## Replacement boundary

Host code owns:

- device memory and allocation classes
- CPU-visible maps
- vertex, index, uniform and storage buffers
- frame rings
- GPU culling and indirect argument storage
- readback/query storage
- deferred upload and lifetime fences

## OoT entry points

The replacement absorbs the work now centered in:

- `gpu_pool_create`
- `ubo_object_block_alloc` / `gpu_mem_block_new`
- `ubo_heap_block_alloc`
- `ubo_ring_16mb`
- `ubo_object_pool_alloc`
- `vbuf_dynamic_map`
- `nvnMemoryPool*` and `nvnBuffer*`

Guest code may continue writing mapped CPU ranges. It must receive addresses from host pool allocations, while shaders receive host handles/device addresses. No NVN pool or buffer object is required in migrated paths.

## Required invariants

- Stable mapping lifetime for each guest-facing pool.
- Explicit read/write access and upload ownership.
- Resource generations for recycled pools and rings.
- Frame-fenced release; no per-command address inference.
- CPU readback is an explicit transfer operation.
- Every pool use is covered by an owned host resource.
