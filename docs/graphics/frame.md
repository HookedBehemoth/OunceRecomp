# Synchronization and present

## Host frame graph

The host frame has explicit resource acquisitions, host draw/dispatch batches, barriers, CPU transfers and present work. Dependencies are represented directly; they are not recovered from NVN events or queue submission order.

## Migration boundary

After scene and UI migration, replace:

- render-job secondary command lists
- layer/gate/compute NVN lists
- `frame_submit_queues`
- `frame_list_end_submit`
- queue fence/event emulation
- `frame_queue_present`

## Lifetime

Every host resource used by a frame carries the frame's fence generation. CPU mappings, target reuse, texture destruction and retired captures wait for the relevant host submissions.

## Present

The host renderer presents its final composition surface. Guest window objects remain compatibility metadata only; they do not own swapchain submission or crop translation.
