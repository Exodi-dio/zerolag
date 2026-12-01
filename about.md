# ZeroLag

Keeps Geometry Dash smooth on weak hardware by automatically trading visual detail for frame rate.

ZeroLag watches frame time while you play. When frames run long it steps down through four quality tiers
(particles, custom particles, low-detail mode, background layers, shader layer). When there is headroom
again it steps back up. Levels are never modified, and gameplay physics is never touched.
