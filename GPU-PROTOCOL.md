<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The Blueberry Pie OS Authors -->
# GPU service version 1

The service name is `com.blueberrypieos.system.gpud.gpu`.
The MIT usage contract is in `pie/gpud_gpu.h` from piedisplay-dev.
Root and video-group members may use it. The audit token identifies each process.
One event port and a server-assigned identifier bind each session.
Clients are trusted because native GPU memory is shared across admitted sessions.
Display and GPU services start independently and share the death registry.

One session core owns buffers, timelines, jobs, waits and accounting.
The selected V3D, Panfrost or Adreno adapter supplies start, stop, open, close, import,
submit, parameter and heap operations. The daemon adds no request copy or RPC
at this boundary. Native command validation and relocation use the received
worker request. Completion reports each job result once.

`HELLO`, `GET_BACKEND`, `STATS` and `GET_MEMORY_LIMITS` are global queries.
They use session zero and no event port. `OPEN` supplies an event port and
selects a client class in `args.values[0]`. The client sets that port's queue
limit to at least 64 with `MACH_PORT_LIMITS_INFO`. A COMPLETE that finds the
queue full stays queued in the service. The service tries again after 1 ms,
doubling the wait up to 64 ms, and keeps the order in which it found the
completions. It logs one line each time a session's queue becomes full. Up to
64 completions wait per session. Later jobs stay unreported until those are
delivered, but their output timeline points are resolved when they finish. After `CLOSE`, completions that do not fit are dropped. Only a dead
event port ends the session. `CLOSE` cancels pending work,
waits for native references and reports the retirement result.
Death follows the same cancellation and retirement path. Death is the event
port becoming a dead name or the opening process exiting. The service watches
the process's task name port after it checks the task's audit token against
the request. A send right to one of the service's own ports is refused.
If the process watch cannot be set up, the service logs it once and the
session ends only through its event port.
Clients watch the bootstrap service send right with MACH_NOTIFY_DEAD_NAME.
Notifications share the event receive queue. A kernel death notification
ends pending waits immediately. The client drops its extra dead-name reference
and avoids further RPCs. It cancels the watch before dropping a live service
right. There is no separate GPU session port to watch.

`IMPORT_SURFACE` carries an IOSurface right and explicit import flags.
Repeated imports with the same permissions reuse a session handle.
`RELEASE_BO` closes a handle. Jobs and retained kernel backing keep their
references and charges. Executable Panfrost imports are at most 16 MiB.
Their GPU address is aligned to the next power of two covering the allocation.
An executable mapping cannot cross a 16 MiB region. V3D rejects that flag.
Invalid placement and exhausted address space return errors.

V3D supports CL, TFU, CSD and CPU submissions. The fixed argument layouts
match the native uapi. Client pointers are offsets into the bounded blob.
V3D uses one device-wide page table. Command-list endpoint checks are
sanity checks for trusted clients. The service checks the first and last
bytes of each list. A chain can continue in a buffer at a higher or lower
address. Only buffers named in the submission get references and reservation
handling for that job. Clients must name every buffer used by the job,
including intermediate buffers in a chain.

A TFU address can start at any texel. From 4 bytes per texel it is a multiple
of 4. Tiled addresses are multiples of 64. For raster and tiled copies,
all input texels must fit in one declared buffer. All output texels
must fit in the first buffer.
Clients should leave 64 bytes after the input. The TFU can read ahead
into unmapped memory. The service does not check those extra bytes.
For chroma addresses, mipmap levels or other formats the service checks
only the first 4 bytes at each address and requires a multiple of 4.

Panfrost supports parameter queries, job-chain submission and sparse heaps.
A job-chain address must lie within a declared ordinary BO. A sparse heap
uses NOEXEC and ALLOC_ON_FAULT. Its backing grows in 2 MiB chunks.
Page-table pools grow in 16 KiB chunks of four 4 KiB tables.
Mapping exhaustion fails that session. Other sessions retain their contexts.

`GET_BACKEND` names the Adreno driver `piegpu-adreno`.
Its private calls are in `include/piegpu_adreno.h`.
`IMPORT_SURFACE` accepts no flags and returns the GPU address.
Each command names its own buffer. A submission can have up to 1024 commands.
A released buffer stays mapped until its jobs finish.
The GPU runs at the lowest speed in its device tree and sleeps after 500 ms idle.

Each submission may carry eight input and eight output timeline points.
Input points must already be reached or promised. A job waits for its inputs
without a time limit, so inputs signalled late from the CPU still work. A
stuck input holds back its job, the job's outputs and every later point on
those timelines, including other sessions' jobs that wait on them. That lasts
until the input is reached, or until the session that submitted the job closes
or its process exits. Closing cancels the job and resolves its outputs in
order. The service logs a job whose input is not reached in 10 s. Private dependency fences
keep the request worker available while inputs wait. Terminal native results
resolve output promises. COMPLETE carries the rendering result and cookie.
An output point establishes retirement. It does not establish valid pixels.
Failures and cancellation preserve ordered output signalling and retry errors.
The service retains the event-driven wake path.

`WAIT_BO` retains a BO and defers its reply while other requests proceed.
Its timeout is relative nanoseconds. Completion returns the remaining timeout.
Each session may have eight deferred waits and 64 timeline references.
The fixed wire arrays bound BOs, jobs, query objects and request data.
Memory allowances are runtime policy. Read `GET_MEMORY_LIMITS` before allocating.

The 120-byte memory-limits payload reports its version and size, class
allowances, device total, display reserve, retained device bytes, available
bytes, session charges and live object count. It includes page tables and
sparse heap backing. Handle close does not refund physical backing.
Panfrost releases backing while the GPU is suspended. When PIEGfx grants the
Mali address-space extension, Panfrost also releases an object while the GPU
runs, once no GPU mapping of it remains. The release names the address spaces
that mapped the object. A failed release turns the extension off, and the
backing then waits for a suspended GPU. When an import finds no room,
Panfrost gives up spare heap chunks and page tables first. If that frees
no space, the service waits up to one second for submitted jobs. Once they
finish, it suspends the GPU and releases retired backing.
It retries the import at most three times and only while backing is released.
An import under retirement pressure drains the same way before admission.
The configuration format and defaults are described in README.md.

The lifecycle state latches the first device failure. Native requests
are gated by the backend's suspend, fault and retirement flags.
Power and reset failures propagate to affected sessions and retained backing.
Panfrost keeps native runtime PM with a one second autosuspend delay. A client
that submits work at least once a second keeps the GPU powered. Idle collection
can suspend hardware and release retired backing while sessions remain open.
Released backing alone does not suspend a busy GPU. Retirement pressure does.
A release refused while the display still holds the surface keeps its GPU
proof. It is retried when the display retires the surface, or within a second,
without another GPU suspension. Other refusals wait for a new GPU proof.
Every release goes through ReleaseMemoryBatch or ReleaseMaliMemoryBatch, so
each refusal logs the kernel's cause. The shutdown summary counts display
refusals apart, since a surface still on screen is expected to be refused.
Successful releases and handles held for GPU retirement are not logged one by
one. A release or batch is logged when it fails, is refused or takes 10 ms or
more. Counts of freed, batched, held and slow releases are logged at most once
a minute while releases happen, and in total at shutdown.
Resume restores the MMU and interrupts before a context can run.
Panfrost retries a job once if it times out before the hardware starts it.
A second timeout before start fails the job with ETIMEDOUT.
Panfrost allows 500 ms of running time plus up to 20 seconds for heap faults.
The client gets ECANCELED for a hung job and ETIMEDOUT if the job cannot
restart within 20.5 seconds of its first start.
Long heap faults can make pie-gpud refuse a system suspend.
On the RK3566 a system suspend first asks pie-gpud through PIEGfx.
If job recovery holds the queues, pie-gpud refuses the suspend.
The GPU service stops the Panfrost job queues and gives running jobs one second
to finish. Queued jobs wait. If a job is still running, or a reset is pending,
the queues restart and pie-gpud refuses the suspend. Otherwise it masks the
Mali interrupts and powers the shader cores, tiler and L2 down. A power-down
that does not finish refuses the suspend. After power-down it detaches the
Mali address spaces, disables its interrupt lines and unmaps the registers
before it answers. The service waits for the resume
after every suspend notice, refused or not. If it touched the GPU, it then
resets it, programs the MMU, unmasks the interrupts, maps the registers again
and restarts the queues, whether or not the GPU was power-cycled. A GPU that
PIEGfx reports as lost fails the device, also when the suspend was refused or
its resume came first. A Mali power call that PIEGfx answers Busy is retried
for up to 3 s, so a power change that meets the suspend window waits for the
resume.
If the last session closes during suspend, the driver stops on resume.
If a wake or job drain returns Busy at last close, the service keeps the
driver loaded. Pending jobs keep their timeouts. Maintenance retries the
stop after the idle delay, or earlier when Mali would power down, and retires
buffers while the stop waits. A new session can reuse the driver in the
meantime. A stop that finds Mali powered off removes the
driver while Mali stays off. Removal refuses new resets, masks and
synchronizes the Mali interrupts, joins the timeout and reset work and masks
the interrupts again before it destroys the job schedulers. The job drain
reports Busy while a reset runs, and Mali stays powered while a reset is
pending or runs. An open that fails keeps the retry and returns its own error.
A failed cleanup is logged and latched. At shutdown the stop waits up to 1 s
for running jobs and job recovery. If they still run, the shutdown reports
Busy and leaves the jobs, their buffers and their fences as they are. A Mali
power-on that a shutdown cancels is not a device failure.
Before Panfrost first starts, the suspend is answered at once and the resume
does nothing.
A Mali clock lookup that PIEGfx answers Busy is retried for up to 3 s, as power
calls are. So a first start that meets a suspend waits, and the kernel refuses
that suspend when the answer does not come in time. The retry sleeps between
tries and ends at shutdown. A start that still fails after a Busy clock lookup
or a suspend notice is not a device failure. The `OPEN` gets BUSY, and the
next `OPEN` starts the GPU again. After a GPU device failure pie-gpud no longer touches the GPU.
It powers the Mali down, answers the suspend and lets PIEGfx decide.
The service waits up to 30 s of awake time for the resume after its answer.
A resume that does not come in that time is handled as a lost GPU.
A reset made by the resume is counted apart from GPU resets in the
statistics.
V3D retains its idle and retained-power collection policies.
On BCM2712 a V3D power-on waits until 2 s after the last power-off. Requests
that need the GPU wait with it. A Mali that answers Busy after a failed
preparation fails like a power failure.

PIEGfx supplies the target DMA mask and reach flag. Native hardware checks
may reject an inconsistent target. They cannot widen that mask.
Every allocation selects cached or write-combined storage. The process
cleans Mali page tables directly. EL0 must be able to issue DC CIVAC.
Other cache publication and CPU access use SyncBuffer.
GPU MMIO is mapped only while powered.
V3D and Mali power transitions drain interrupt handlers and checked register
access before unmapping every GPU register region. Driver addresses remain
opaque logical tokens. Each checked access resolves through the current
hardware mapping. Successful On or Reset maps fresh addresses before restoring
interrupt subscriptions. Off keeps register access unavailable. Mali kernel
revocation never leaves an old hardware address usable through a token.
Power or reset failure latches the first error in the failed lifecycle state.
Queued native jobs, COMPLETE and deferred WaitBO replies receive that error.
Subsequent transitions and collection make no hardware retries. Backing whose
retirement is unproved stays retained until connection cleanup. A successful
reset does not itself authorize release. MMU retirement must be proved again.

The native arm64 request is 18216 bytes, the call is 17968 bytes and the
argument union is 384 bytes. Replies are 568 bytes and COMPLETE is 64 bytes.
The build asserts sizes, offsets and native payload layouts.
Unused descriptors, fields, array entries and padding are zero.
There is no arbitrary ioctl or process-pointer transport.
