/*
 * Arithmetic that the whole game shares: angle units, random numbers, lengths,
 * magnitudes and rounding, and the float routines of math_library.c.
 */

#ifndef MATH_UTIL_H
#define MATH_UTIL_H

#include <ultra64.h>

#include "system/c_language.h"

// Converts binary angles, where 0x10000 is a turn, to radians
#define BINARY_ANGLE_TO_RADIANS (3.1415927f / 32768.0f)
// Keeps a binary angle within one turn
#define BINARY_ANGLE_MASK 0xFFFF
// A full turn as a binary angle
#define BINARY_ANGLE_TURN 0x10000
#define BINARY_ANGLE_HALF_TURN (BINARY_ANGLE_TURN / 2)
#define BINARY_ANGLE_QUARTER_TURN (BINARY_ANGLE_TURN / 4)
// A full turn in degrees
#define DEGREES_PER_TURN 360
// Converts radians to binary angles
#define RADIANS_TO_BINARY_ANGLE (32768.0 / (f32)M_PI)
// A quarter turn in radians
#define QUARTER_TURN_RADIANS 1.5707964f
// A full turn in radians
#define FULL_TURN_RADIANS (2 * M_PI)

#define HUNDREDTHS_PER_WHOLE 100
#define PERCENT_PER_WHOLE 100

// The linear congruential step that the game's random generators share
#define RANDOM_MULTIPLIER 0x5D588B65
#ifdef AVOID_UB
// The seeds are signed, which C leaves the multiply's overflow undefined
// for: an unsigned multiply gives the same bits
#    define NextRandomSeed(seed) (((u32)(seed) * RANDOM_MULTIPLIER) + 1)
#else
#    define NextRandomSeed(seed) (((seed) * RANDOM_MULTIPLIER) + 1)
#endif

// Angles as floats: sinf and atan2f work in radians, guRotate in degrees
typedef f32 Radians;
typedef f32 Degrees;

// An angle where BINARY_ANGLE_TURN is a full turn, as the game stores them
typedef u16 BinaryAngle;
// A binary angle stored signed, from minus a half turn to under a half turn
typedef s16 SignedBinaryAngle;
// An angle in binary angle units stored as a SignedBinaryAngle: truncated to
// a word, whose low half it keeps, so that angles past a half turn wrap. C
// leaves converting a float outside a short's range undefined, so builds that
// avoid undefined behavior truncate to a word first.
#ifdef AVOID_UB
#    define TruncateToSignedBinaryAngle(angle) ((SignedBinaryAngle)(s32)(angle))
#else
#    define TruncateToSignedBinaryAngle(angle) (angle)
#endif
// A binary angle held in a full word, as some routines take and return one
typedef s32 WideBinaryAngle;

// A binary angle in radians, taken as unsigned so that the result is from 0
// up to a full turn
#define BinaryAngleToRadians(angle) ((BinaryAngle)(angle) * BINARY_ANGLE_TO_RADIANS)
// Radians in binary angle units, as a double for the caller to convert
#define RadiansToBinaryAngle(radians) ((radians) * RADIANS_TO_BINARY_ANGLE)

// Conversions between degrees and radians
#define DegreesToRadians(degrees) ((degrees) * (M_PI / 180))
#define RADIANS_TO_DEGREES (1.0 / ((f32)M_PI / 180.0))
// Pi / 180 in single precision, a step above the float nearest it. KMC GCC's
// fast math turns (f32)M_PI / 180 into this product; written out, it gives the
// same float without fast math too.
#define DEGREES_TO_RADIANS ((f32)M_PI * (1.0f / 180))
/* clang-format off */

// An identity matrix in Mtx's fixed point: the integer halves, two to a word,
// then the fractions
#define IDENTITY_MTX \
    { \
        { \
            {0x10000, 0, 1, 0}, \
            {0, 0x10000, 0, 1}, \
            {0, 0, 0, 0}, \
            {0, 0, 0, 0}, \
        } \
    }
/* clang-format on */

// The magnitude of an integer, evaluating the value once
#define Abs(value) \
    ({ \
        s32 absValue = (value); \
        (absValue < 0) ? -absValue : absValue; \
    })

// The magnitude of a float, evaluating the value once. Unlike fabsf, it
// leaves -0.0f negative.
#define AbsFloat(value) \
    ({ \
        f32 absValue = (value); \
        (absValue < 0.0f) ? -absValue : absValue; \
    })

// A float moved half a unit toward zero, as the title positions are before
// converting them to whole pixels
#define HalfTowardZero(value) ((value) < 0.0f ? (value) + 0.5f : (value) - 0.5f)
// value rounded up to a multiple of alignment, which is a power of two
#define RoundUpTo(value, alignment) (((value) + (alignment) - 1) & ~((alignment) - 1))

// Whether a 2D delta is zero on both axes, and so has no length. The game
// tests this to skip drawing a line of no length; testing for a length with
// != and || instead changes the code.
static inline Boolean IsZeroLength2D(f32 x, f32 y) {
    return x == 0.0f && y == 0.0f;
}

u32 IntLength3D(s32 x, s32 y, s32 z);
u32 IntLength2D(s32 x, s32 y);
void SetRandomSeed(s32 seed);
s32 NextRandom(void);
f32 Length2D(f32 x, f32 y);
f32 Length3D(f32 x, f32 y, f32 z);
u16 ComputeCrc16(u8 *bytes, u32 size);
s32 ReportDivisionError(void);

// math_library.c
float acosf(float x);
float atan2f(float y, float x);
float atanf(float x);

// The game's own fabsf, an abs.s instruction in inline assembly
#ifdef __mips__
static inline float fabsf(float value) {
    float magnitude;

    __asm__ volatile("abs.s %0, %1" : "=f"(magnitude) : "f"(value));
    return magnitude;
}
#else
// Other CPUs have no abs.s to place, and the library's fabsf is the same
float fabsf(float value);
#endif

// Built into GCC, which compiles it to a sqrt.s instruction
float sqrtf(float value);

#endif
