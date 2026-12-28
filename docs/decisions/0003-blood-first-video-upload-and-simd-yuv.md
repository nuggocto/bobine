# 0003 · Blood-first video upload and SIMD YUV conversion

- Status: accepted
- Date: 2026-12-28

## Context

Video frames arrive as planar YUV420p from `ffv1.Decoder.decode_into`. The
window expects RGBA8 through `Window.upload_image` once and `Window.replace_image`
for later frames. Conversion runs on every presented frame, so it must not copy
the decoded planes or allocate heap buffers in the steady state.

Blood `0.0.25` gives us two useful tools: `std.simd.f32x8` with fused
multiply-add, and ordinary fixed-point integer arithmetic. The SIMD path is
fast but float rounding can drift by a code value near half-way cases, so it
cannot be trusted as its own test oracle.

## Decision

Keep two converters and test one against the other.

The scalar converter uses Q16 integer coefficients for BT.601 and BT.709 in
limited or full range. It is the reference implementation and the readable
fallback. Chroma upsampling (vertical 3:1 filtering plus the `.Left` and
`.Center` horizontal placements) uses shared integer helpers so both converters
see identical chroma samples.

The SIMD converter hoists chroma location checks and vertical chroma filtering
per 8-pixel interior block, folds Y scaling and rounding into one `f32x8.fma`,
computes the RGB matrix with `fma`, `clamp`, and `to_i32`, and stores 8 RGBA
pixels at once through `u8x32.store`. Boundary and trailing pixels fall back
to the shared scalar path so odd widths, narrow frames, and padded strides
stay exact. Both converters validate strides and buffer bounds before touching
pixels.

The scalar and SIMD converters write into caller-supplied RGBA8 slices with
zero internal allocations, enforced by `@budget(max_heap_allocs: 0)` tests.
The live `ffv1_decode_worker` allocates a right-sized `Vec<u8>` per queued
`ReadyPicture`, so ownership moves across `BoundedQueue<ReadyPicture>` within
the 256 MiB video memory ceiling. The UI uploads the first picture with
`Window.upload_image` and later pictures with `Window.replace_image` while
keeping the image ID from the first upload. The scalar converter stays wired
beside the SIMD one as a comparison path.

## Trade-offs

Two implementations cost extra code and differential tests. That is cheaper
than debugging a one-off color error with no independent result, and the scalar
Q16 path also covers hosts or future targets where the vector path is
inconvenient. `f32x8` FMA is available in the pinned toolchain and folds to
AVX2 or NEON without hand-written intrinsics; hand-rolling integer SIMD would
cost more code for no gain on the CPU path.

## Escalation trigger

Escalate from CPU conversion and `replace_image` to reusable textures first,
then a Linux Vulkan/DMA-BUF import with a YUV shader, only when measurement on
the reference host shows the conversion plus upload stage is the slowest stage
and consumes more than 12 ms per 1080p60 frame on average, or drops frames over
a ten-minute 1080p60 run while the decode and audio queues are not full. Keep
the CPU path for comparison and fallback after any switch.
