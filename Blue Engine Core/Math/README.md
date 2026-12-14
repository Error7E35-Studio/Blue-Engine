# Blue math boundaries

`Affine.h` uses the existing Float32 API. `Double.h` exposes the independent
`BlueDoubleMathAPI` through `Blue::Math::Double`; its inputs, temporaries and
outputs retain IEEE-754 binary64 precision. No float conversion is hidden in
the Double API.

Both APIs preserve their own versioned layouts. The existing `ISIMD` vtable,
Float32 API and architecture interface version are unchanged. The Double API
adds one exported getter, `BlueArchitecture_GetDoubleMathAPI(1, sizeof(...))`.

```cpp
#include "Double.h"
double world[3]{1099511627776.125, 0.25, -0.5};
double result[3];
double transform[12]{1,0,0,0, 0,1,0,0, 0,0,1,0};
Blue::Math::Double::TransformPoints(result, sizeof(result), transform,
                                   world, sizeof(world), 1);
```

Double operations include add, multiply, genuinely fused multiply-add, batched
row-major 3x4 affine composition, and strided XYZ point transformation. Strides
are bytes, at least 24 and divisible by 8. A zero count is a no-op even for null
buffers. Exact input/output aliasing is supported (matching point strides);
partial overlap and point-output/matrix overlap are unsupported. Composition
retains separate multiply/add ordering. Inputs remain caller-owned.

Hardware paths and tails live in the AVX-512, AVX2, AArch64 NEON, RV64 RVV and
PPC64LE VSX assembly files. C++ selects the CPU/OS-validated backend. Automatic
x64 selection prefers AVX-512; explicit `BLUE_SIMD_FORCE` diagnostics still work.
The scalar fallback uses doubles and `std::fma`.

This prepares mathematical operations for future Double coordinates. Current
entity, network, physics and rendering coordinate structures keep their existing
layouts; a complete world-coordinate migration requires separate versioned APIs
and explicit conversion at the Source/Bridge boundary.
