# Bullet's contact code

From [Bullet](https://github.com/bulletphysics/bullet3) 3.24 (Ubuntu's
`bullet_3.24+dfsg.orig.tar.xz`, the release `tools/physref` compares
against), under the zlib license (`LICENSE.txt`), which the GNU GPL version 3
allows in Guar.

OpenMW moves actors by sweeping their boxes through the world with Bullet,
and pushes them out of what they're stuck in with Bullet's contact test. How
Bullet rounds decides what a step up, a slope or a corner does, so Guar runs
the same code on each triangle a body may touch (`source/physics/
bulletcast.cpp`, in double precision as OpenMW builds it).

Copied unchanged, in Bullet's own layout so they can be compared with new
versions file by file:

- `BulletCollision/NarrowPhaseCollision/`: `btContinuousConvexCollision` (the
  sweep), `btConvexCast`, `btGjkPairDetector` and `btVoronoiSimplexSolver`
  (GJK: how far apart two shapes are), `btGjkEpaPenetrationDepthSolver` and
  `btGjkEpa2` (how deep they overlap), and the headers they share.
- `BulletCollision/CollisionShapes/btCollisionMargin.h`; `LinearMath/`
  `btScalar.h`, `btVector3.h`, `btMinMax.h`, `btAlignedAllocator.h`.

Guar's own stand-ins for Bullet headers those include, with only what they
use:

- `LinearMath/btTransform.h`, `btTransformUtil.h`: where a shape is, without
  a turn: an actor's box stays aligned with the world, and triangles are
  already placed. Bullet's own multiplies by an identity matrix and works out
  turns of nothing, which gives the same numbers.
- `LinearMath/btIDebugDraw.h`: draws nothing.
- `BulletCollision/CollisionShapes/btConvexShape.h`: a box or a triangle, as
  Bullet's `btBoxShape` and `btTriangleShape` answer; `btConvexInternalShape.h`,
  `btSphereShape.h` and `btStaticPlaneShape.h`: named by code Guar never runs.

`tests/host/test_bulletcast.cpp` compares them with the PC's own Bullet, bit
for bit, when it's installed (`libbullet-dev`), and `tools/physref` walks
Guar's movement beside OpenMW's.
