# Gameplay rendering implementation

## Player-effect batches

`WorldRenderer::youAreHere` draws a 36-line arrival indicator.
`WorldRenderer::invulRing` draws a 24-point protection ring. The renderer accepts
immediate, ordered point and independent-line batches:

- GL4 uploads the batch once and calls `glDrawArrays` once.
- GL1 uses one `glBegin`/`glEnd` pair per batch.
- Other renderers inherit the original scalar operation sequence.
- Local arrival and protection each use one batch per player; the protection
  bonus reuses the same ring path.
- The canonical network presenter batches its 15-point arrival and 24-point
  protection rings. With both effects active, GL4 and GL1 make two submissions
  per player in either presenter.
- Vertex coordinates, primitive order, sizes, colors, depth/blend state and
  effect timing are preserved. Batches stay within each existing effect rather
  than sorting transparent objects or moving them across other draws.
- Small fixed-size stack arrays avoid new per-frame heap allocations. No new
  shader, extension, instancing, persistent mapping or GPU feature is required.

## Hardware compatibility

The desktop `gl4` backend currently requests OpenGL 4.3; `gl1` requests an OpenGL
2.0 compatibility context. The optimization raises neither requirement and improves
both paths. A future OpenGL 3.3 desktop path could broaden reach, but would require
auditing shader versions and program-uniform APIs, not merely lowering the context
version. Advanced GPU-only batching is unnecessary for these small 2D workloads.
