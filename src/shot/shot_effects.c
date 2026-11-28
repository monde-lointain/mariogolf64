/*
 * The sparks thrown off the ball by a driven shot or a hit on the flagstick,
 * and the trail that the club leaves through the swing. Each burst of sparks
 * spreads from a point that stays fixed in the world.
 */

#include "shot/shot_effects.h"

#include <ultra64.h>

#include "audio/sound.h"
#include "camera/camera.h"
#include "camera/view_projection.h"
#include "characters/character_model.h"
#include "course/course_space.h"
#include "course/hole_creatures.h"
#include "game/game.h"
#include "math/curve.h"
#include "math/geometry.h"
#include "math/math_util.h"
#include "round/movie.h"
#include "round/round_events.h"
#include "round/round_hud.h"
#include "screen/display_list.h"
#include "screen/screen.h"
#include "shot/current_shot.h"
#include "shot/golf_balls.h"
#include "shot/particle_effects.h"
#include "system/asset.h"
#include "system/compiler.h"
#include "system/heap.h"
#include "system/memory_address.h"

#define SPARK_COUNT 30
#define SPARK_BURST_COUNT 5
#define NO_SPARK_BURST (-1)
// The frames a spark lives and a burst's timer starts at
#define SPARK_LIFE 10
#define SPARK_BURST_TIME 20

// The impact flash's sparks, spread around the ball at random speeds, each
// turned off its even spacing by a random whole number of degrees
#define IMPACT_SPARK_COUNT 20
#define IMPACT_SPARK_SPACING (M_PI * (2.0f / IMPACT_SPARK_COUNT))
#define IMPACT_SPARK_TURN_MIN (-10)
#define IMPACT_SPARK_TURN_RANGE 20
#define IMPACT_SPARK_SPEED_MIN 8.0f
#define IMPACT_SPARK_SPEED_RANGE 16
// The flagstick's sparks, spread evenly at one speed
#define FLAGSTICK_SPARK_COUNT 10
#define FLAGSTICK_SPARK_SPACING (M_PI * (2.0f / FLAGSTICK_SPARK_COUNT))
#define FLAGSTICK_SPARK_SPEED 12.0f

enum SparkKind {
    SPARK_KIND_FLAGSTICK,
    SPARK_KIND_IMPACT
};

typedef u8 SparkKind;

#define IMPACT_FLASH_FULL_LEVEL 255

#define ASSET_SPARK_IMAGE 0x561
#define ASSET_SWING_TRAIL_IMAGE 0x973
#define SHARED_EFFECT_IMAGES_SIZE \
    (FIRST_SHARED_EFFECT_SLOT_OFFSET + (SHARED_EFFECT_SLOT_COUNT * SHARED_EFFECT_SLOT_SIZE))
#define ASSET_PLAIN_CONTACT_IMAGE 0x6AD
#define ASSET_PUTT_CONTACT_IMAGE 0x969

enum SwingTrailState {
    SWING_TRAIL_NONE,
    SWING_TRAIL_SHOWN,
    SWING_TRAIL_FADING
};

typedef s32 SwingTrailState;

// The character points at the two edges of the trail
#define SWING_TRAIL_OUTER_POINT 8
#define SWING_TRAIL_INNER_POINT 7

// The trail's edges, in the order of each pair of the ribbon's vertex slots,
// each with a vertex in f_SwingTrailVertices and a matrix in each row of
// f_SwingTrailMatrices
enum SwingTrailEdge {
    SWING_TRAIL_OUTER_EDGE,
    SWING_TRAIL_INNER_EDGE
};

// The frames of the swing recorded, each a sample of both points
#define SWING_TRAIL_SAMPLES 14
// Each kind's samples, set apart though they are the same
#define POWER_SHOT_SWING_TRAIL_SAMPLES 14
#define NORMAL_SHOT_SWING_TRAIL_SAMPLES 14
#define SWING_TRAIL_SAMPLES_MAX 56
// The path between the samples, SWING_TRAIL_STEPS_PER_SAMPLE steps to a
// sample. InterpolateHermite reads a step's sample and the two after it, so the
// path leaves out the last two samples' steps.
#define SWING_TRAIL_STEPS_PER_SAMPLE 2
#define SWING_TRAIL_PATH_LENGTH (SWING_TRAIL_SAMPLES * SWING_TRAIL_STEPS_PER_SAMPLE)
#define SWING_TRAIL_UNREACHED_STEPS (2 * SWING_TRAIL_STEPS_PER_SAMPLE)
#define SWING_TRAIL_MATRIX_COUNT 64
#define SWING_TRAIL_SEGMENTS 15
#define SWING_TRAIL_FULL_ALPHA OPAQUE_ALPHA
// The inner edge's alpha at the trail's head while the trail is at its full
// alpha. It falls off towards the tail, and the outer edge's alpha is 0.
#define SWING_TRAIL_HEAD_ALPHA 191.0f
// How far the trail's alpha falls each frame while it is shown, and while it
// fades
#define SWING_TRAIL_SHOWN_ALPHA_STEP 4
#define SWING_TRAIL_FADING_ALPHA_STEP 16
#define SWING_TRAIL_IMAGE_WIDTH 64
#define SWING_TRAIL_IMAGE_HEIGHT 32
// The S coordinate across the whole trail, the image's width in 10.5 fixed
// point
#define SWING_TRAIL_TEXTURE_LENGTH TexelCoordinate(SWING_TRAIL_IMAGE_WIDTH)

#define SPARK_IMAGE_SIZE 32
#define SPARK_DRAG 0.98f
#define SPARK_MODEL_Z (-100.0f)
#define SPARK_MODEL_SCALE 0.1f
// Texture rectangles beyond these screen coordinates would overflow
#define SPARK_SCREEN_COORDINATE_MAX 511
// Whether a screen coordinate lies within SPARK_SCREEN_COORDINATE_MAX of 0
#define IsSparkCoordinateInRange(coordinate) \
    ((coordinate) >= -SPARK_SCREEN_COORDINATE_MAX && (coordinate) <= SPARK_SCREEN_COORDINATE_MAX)

// Counts the frames from the last impact flash, back to 0 after 100
static s32 f_ImpactFrameCount = 0;
static Vtx f_SparkVertices[TRIANGLE_VERTEX_COUNT] = {
    {{{0, 160, 0}, 0, {0, 0}, {0xFF, 0x40, 0x00, 0xFF}}},
    {{{-12, -480, 0}, 0, {0, 0}, {0xFF, 0xFA, 0x7F, 0xDC}}},
    {{{12, -480, 0}, 0, {0, 0}, {0xFF, 0xFA, 0x7F, 0xDC}}},
};
static s32 f_UnusedWordsAfterSparkVertices[2] UNUSED = {0};
static s32 f_SwingTrailPathLength = 0;
static s32 f_SwingTrailSampleCount = SWING_TRAIL_SAMPLES;
// The ring of matrices that f_SwingTrailHead turns backwards through
static s32 f_SwingTrailHead = 0;
static SwingTrailKind f_SwingTrailKind = SWING_TRAIL_KIND_FADE;
static s32 f_SwingTrailPathIndex = 0;
static s32 f_SwingTrailLength = 0;
static SwingTrailState f_SwingTrailState = SWING_TRAIL_NONE;
static s32 f_SwingTrailAlpha = SWING_TRAIL_FULL_ALPHA;
// A vertex at the origin for each edge of the trail
static Vtx f_SwingTrailVertices[RIBBON_EDGE_COUNT] = {
    {{{0, 0, 0}, 0, {0, 0}, {0xFF, 0xFF, 0xFF, 0x00}}},
    {{{0, 0, 0}, 0, {0, 0}, {0xC8, 0xDC, 0xC8, 0xBF}}},
};
static Mtx f_SwingTrailOrigin = IDENTITY_MTX;

static Mtx f_SwingTrailProjections[DRAW_BUFFER_COUNT];
static Mtx f_SparkMatrices[DRAW_BUFFER_COUNT][SPARK_COUNT];
// Each spark's offset from its burst's point on screen, and its speed
static Vec2 f_SparkOffsets[SPARK_COUNT];
static Vec2 f_SparkVelocities[SPARK_COUNT];
static Radians f_SparkAngles[SPARK_COUNT];
// The frames each spark has left; 0 when unused
static u8 f_SparkLives[SPARK_COUNT];
static SparkKind f_SparkKinds[SPARK_COUNT];
static u8 f_SparkBursts[SPARK_COUNT];
// Each burst's age in frames, or NO_SPARK_BURST
static s8 f_SparkBurstAges[SPARK_BURST_COUNT];
static u8 f_SparkBurstTimers[SPARK_BURST_COUNT];
static CoursePoint f_SparkBurstPoints[SPARK_BURST_COUNT];
static ImageAsset *f_SparkImage;
static ImageAsset *f_SwingTrailImage;
static Mtx f_SwingTrailMatrices[SWING_TRAIL_MATRIX_COUNT][RIBBON_EDGE_COUNT];
static Vec3 f_SwingTrailOuterPath[SWING_TRAIL_PATH_LENGTH];
static Vec3 f_SwingTrailInnerPath[SWING_TRAIL_PATH_LENGTH];

u8 g_UnusedBytesAfterInnerTrailPath[0x18];

void ResetShotEffects(void) {
    s32 i;

    f_ImpactFrameCount = 0;
    g_ImpactFlashState = IMPACT_FLASH_NONE;
    g_ContactEffectAge = NO_CONTACT_EFFECT_AGE;
    for (i = 0; i != SPARK_BURST_COUNT; i++) {
        f_SparkBurstAges[i] = NO_SPARK_BURST;
    }

    for (i = 0; i != SPARK_COUNT; i++) {
        f_SparkLives[i] = 0;
    }
}

void ClearShotEffects(ClearKind kind) {
    osSyncPrintf("effect Clear!%d\n", kind);
    ShowWindFlyGuy(FLY_GUY_HIDDEN);
    StartShotEffect(SHOT_EFFECT_NONE);
    ClearEffects();
    f_ImpactFrameCount = 0;
    g_ImpactFlashState = IMPACT_FLASH_NONE;
    ClearHoleCreatures();
    StartContactEffect(CONTACT_EFFECT_NONE);
    if (kind == CLEAR_KIND_NICE_SHOT_BANNER) {
        StartBanner(BANNER_HIDE_NICE_SHOT);
    }

    if (kind == CLEAR_KIND_ALL) {
        StartMovie(MOVIE_NONE);
        StartBanner(BANNER_NONE);
    }

    ResetBallAfterimage();
    StartSwingTrail(SWING_TRAIL_KIND_CLEAR);
}

void StopAllSounds(void) {
    SoundChannel channel;

    for (channel = 0; channel != SOUND_CHANNEL_COUNT; channel++) {
        StopSound(channel);
    }
}

// Returns the index of a burst that was free and is now started, or
// NO_SPARK_BURST
s32 StartSparkBurst(void) {
    s32 startedIndex = NO_SPARK_BURST;
    s32 burstIndex;

    for (burstIndex = 0; burstIndex != SPARK_BURST_COUNT; burstIndex++) {
        if (f_SparkBurstAges[burstIndex] == NO_SPARK_BURST) {
            startedIndex = burstIndex;
            f_SparkBurstAges[burstIndex] = 1;
            f_SparkBurstTimers[startedIndex] = SPARK_BURST_TIME;
            break;
        }
    }

    return startedIndex;
}

// Throws sparks off the ball as a driver strikes it, and flashes the golfer
void StartImpactSparks(void) {
    s32 sparkCount = 0;
    s32 burstIndex;
    s32 sparkIndex;

    f_ImpactFrameCount = 1;
    burstIndex = StartSparkBurst();
    if (burstIndex != NO_SPARK_BURST) {
        f_SparkBurstPoints[burstIndex][AXIS_X] = g_CurrentShot.ballPosition[AXIS_X];
        f_SparkBurstPoints[burstIndex][AXIS_Y] = g_CurrentShot.ballPosition[AXIS_Y];
        f_SparkBurstPoints[burstIndex][AXIS_Z] = g_CurrentShot.ballPosition[AXIS_Z];
        for (sparkIndex = 0; sparkIndex != SPARK_COUNT; sparkIndex++) {
            if (f_SparkLives[sparkIndex] == 0) {
                f32 speed;

                f_SparkOffsets[sparkIndex][AXIS_X] = 0;
                f_SparkOffsets[sparkIndex][AXIS_Y] = 0;
                f_SparkAngles[sparkIndex] = ((f32)sparkCount * IMPACT_SPARK_SPACING) +
                    DegreesToRadians(
                        (guRandom() % IMPACT_SPARK_TURN_RANGE) + IMPACT_SPARK_TURN_MIN
                    );
                f_SparkKinds[sparkIndex] = SPARK_KIND_IMPACT;
                speed = (guRandom() % IMPACT_SPARK_SPEED_RANGE) + IMPACT_SPARK_SPEED_MIN;
                f_SparkVelocities[sparkIndex][AXIS_X] = sinf(f_SparkAngles[sparkIndex]) * speed;
                sparkCount++;
                f_SparkVelocities[sparkIndex][AXIS_Y] = -cosf(f_SparkAngles[sparkIndex]) * speed;
                f_SparkLives[sparkIndex] = SPARK_LIFE;
                f_SparkBursts[sparkIndex] = burstIndex;
            }

            if (sparkCount == IMPACT_SPARK_COUNT) {
                break;
            }
        }
    }

    g_ImpactFlashState = IMPACT_FLASH_FADING;
    g_ImpactFlashLevel = IMPACT_FLASH_FULL_LEVEL;
}

void LoadShotEffectImages(void) {
    EncodedAsset asset;

    f_SparkImage = AllocMemory(OpenEncodedAsset(ASSET_SPARK_IMAGE, &asset));
    ReadEncodedAsset(f_SparkImage, &asset);
    f_SwingTrailImage = AllocMemory(OpenEncodedAsset(ASSET_SWING_TRAIL_IMAGE, &asset));
    ReadEncodedAsset(f_SwingTrailImage, &asset);
    g_SharedEffectImages = AllocMemory(SHARED_EFFECT_IMAGES_SIZE);
    OpenEncodedAsset(ASSET_PLAIN_CONTACT_IMAGE, &asset);
    ReadEncodedAsset(g_SharedEffectImages, &asset);
    OpenEncodedAsset(ASSET_PUTT_CONTACT_IMAGE, &asset);
    ReadEncodedAsset(ImageAt(g_SharedEffectImages, PUTT_CONTACT_IMAGE_OFFSET), &asset);
}

void FreeShotEffectImages(void) {
    FreeMemory(&f_SparkImage);
    FreeMemory(&f_SwingTrailImage);
    FreeMemory(&g_SharedEffectImages);
}

// Does nothing; the flag gives off no sparks
void StartFlagSparks(CoursePoint point UNUSED) {
}

// Throws a ring of sparks off the flagstick at point
void StartFlagstickSparks(CoursePoint point) {
    s32 sparkCount = 0;
    s32 burstIndex = StartSparkBurst();
    s32 sparkIndex;

    if (burstIndex != NO_SPARK_BURST) {
        f_SparkBurstPoints[burstIndex][AXIS_X] = point[AXIS_X];
        f_SparkBurstPoints[burstIndex][AXIS_Y] = point[AXIS_Y];
        f_SparkBurstPoints[burstIndex][AXIS_Z] = point[AXIS_Z];
        for (sparkIndex = 0; sparkIndex != SPARK_COUNT; sparkIndex++) {
            if (f_SparkLives[sparkIndex] == 0) {
                f_SparkOffsets[sparkIndex][AXIS_X] = 0;
                f_SparkOffsets[sparkIndex][AXIS_Y] = 0;
                f_SparkAngles[sparkIndex] = (f32)sparkCount * FLAGSTICK_SPARK_SPACING;
                f_SparkKinds[sparkIndex] = SPARK_KIND_FLAGSTICK;
                sparkCount++;
                f_SparkVelocities[sparkIndex][AXIS_X] =
                    sinf(f_SparkAngles[sparkIndex]) * FLAGSTICK_SPARK_SPEED;
                f_SparkVelocities[sparkIndex][AXIS_Y] =
                    -cosf(f_SparkAngles[sparkIndex]) * FLAGSTICK_SPARK_SPEED;
                f_SparkLives[sparkIndex] = SPARK_LIFE;
                f_SparkBursts[sparkIndex] = burstIndex;
            }

            if (sparkCount == FLAGSTICK_SPARK_COUNT) {
                break;
            }
        }
    }
}

// The impact flash rises in a few frames and fades more slowly
#define IMPACT_FRAME_COUNT_END 100
#define IMPACT_FLASH_RISE_STEP 64
#define IMPACT_FLASH_FADE_STEP 32
#define IMPACT_FLASH_LOWEST_LEVEL 1
#define SPARK_BURST_SHOWN 1
#define SPARK_BURST_HIDDEN (-1)
#define SPARK_BURST_AGE_MAX 127
// A burst's sparks are sized by its distance and grow with its age
#define SPARK_DISTANCE_SCALE 0.3f
#define SPARK_SCALE_MAX 2.0f
#define SPARK_AGE_GROWTH 0.0625f
#define SPARK_START_SIZE 0.3f
#define SPARK_IMAGE_HALF_SIZE 8.0f
// Texels per pixel in s5.10 fixed point, for SPARK_IMAGE_SIZE / 2 texels across
// the half size
#define SPARK_TEXTURE_STEP_SCALE 2048.0f
#define SPARK_NO_TEXTURE_STEP 0xFFFF

// Moves the sparks and draws them at their bursts' points on screen, the
// flagstick's as sprites and the impact's as triangles, and steps the impact
// flash that lights the golfer
void DrawSparks(Gfx **displayListHead) {
    Vec3 rotation;
    Vec3 translation;
    Vec3 scale;
    Mat4 matrix;
    ScreenPoint point;
    f32 burstScales[SPARK_BURST_COUNT];
    s32 burstShown[SPARK_BURST_COUNT];
    s32 burstPoints[SPARK_BURST_COUNT][AXIS_COUNT];
    s32 burstHalfSizes[SPARK_BURST_COUNT];
    s32 burstTextureSteps[SPARK_BURST_COUNT];
    Gfx *gfx = *displayListHead;
    f32 size;
    f32 halfSize;
    s32 burstIndex;
    s32 left;
    s32 top;
    s32 i;

    if (f_ImpactFrameCount != 0) {
        if (++f_ImpactFrameCount == IMPACT_FRAME_COUNT_END) {
            f_ImpactFrameCount = 0;
        }

        if (g_ImpactFlashState == IMPACT_FLASH_RISING) {
            g_ImpactFlashLevel += IMPACT_FLASH_RISE_STEP;
            if (g_ImpactFlashLevel > IMPACT_FLASH_FULL_LEVEL) {
                g_ImpactFlashLevel = IMPACT_FLASH_FULL_LEVEL;
                g_ImpactFlashState = IMPACT_FLASH_FADING;
            }
        }
        else if (g_ImpactFlashState == IMPACT_FLASH_FADING) {
            g_ImpactFlashLevel -= IMPACT_FLASH_FADE_STEP;
            if (g_ImpactFlashLevel < 0) {
                g_ImpactFlashLevel = IMPACT_FLASH_LOWEST_LEVEL;
                g_ImpactFlashState = IMPACT_FLASH_NONE;
            }
        }
    }

    for (i = 0; i != SPARK_BURST_COUNT; i++) {
        if (f_SparkBurstAges[i] != NO_SPARK_BURST) {
            if (ProjectPoint(
                    f_SparkBurstPoints[i][AXIS_X] * COURSE_TO_WORLD_SCALE,
                    f_SparkBurstPoints[i][AXIS_Y] * COURSE_TO_WORLD_SCALE,
                    f_SparkBurstPoints[i][AXIS_Z] * COURSE_TO_WORLD_SCALE,
                    &point
                ) < 0) {
                size = (f_SparkBurstAges[i] * SPARK_AGE_GROWTH) + SPARK_START_SIZE;
                burstShown[i] = SPARK_BURST_SHOWN;
                burstPoints[i][AXIS_X] = point.x;
                burstPoints[i][AXIS_Y] = point.y;
                burstPoints[i][AXIS_Z] = point.depth;
                burstScales[i] = point.scaleX * SPARK_DISTANCE_SCALE;
                if (burstScales[i] > SPARK_SCALE_MAX) {
                    burstScales[i] = SPARK_SCALE_MAX;
                }

                halfSize = size * SPARK_IMAGE_HALF_SIZE;
                burstHalfSizes[i] = burstScales[i] * halfSize;
                if (burstHalfSizes[i] > 0) {
                    burstTextureSteps[i] = SPARK_TEXTURE_STEP_SCALE / (burstScales[i] * size);
                }
                else {
                    burstTextureSteps[i] = SPARK_NO_TEXTURE_STEP;
                }
            }
            else {
                burstShown[i] = SPARK_BURST_HIDDEN;
            }

            if (f_SparkBurstAges[i] < SPARK_BURST_AGE_MAX) {
                f_SparkBurstAges[i]++;
            }
        }
        else {
            burstShown[i] = SPARK_BURST_HIDDEN;
        }
    }

    gDPPipeSync(gfx++);
    AppendSyncedRdpState(gfx, gDPSetCycleType, G_CYC_1CYCLE);
    gDPPipeSync(gfx++);
    gDPSetAlphaDither(gfx++, G_AD_DISABLE);
    AppendSyncedRdpState(gfx, gDPSetTextureLUT, G_TT_NONE);
    gSPTexture(gfx++, TEXTURE_SCALE_HALF, TEXTURE_SCALE_HALF, 0, G_TX_RENDERTILE, G_ON);
    AppendSyncedRdpState(gfx, gDPSetTexturePersp, G_TP_NONE);
    gDPSetPrimColor(gfx++, 0, 0, 255, 255, 0, OPAQUE_ALPHA);
    gDPSetCombineLERP(
        gfx++,
        0,
        0,
        0,
        PRIMITIVE,
        0,
        0,
        0,
        TEXEL0,
        0,
        0,
        0,
        PRIMITIVE,
        0,
        0,
        0,
        TEXEL0
    );
    gDPPipeSync(gfx++);
    gDPSetAlphaCompare(gfx++, G_AC_THRESHOLD);
    gDPSetBlendColor(gfx++, 255, 255, 255, 1);
    gDPPipeSync(gfx++);
    gDPSetRenderMode(gfx++, G_RM_TEX_EDGE, G_RM_TEX_EDGE2);
    gDPPipeSync(gfx++);
    gDPSetTextureFilter(gfx++, G_TF_BILERP);
    gDPLoadTextureBlock_4b(
        gfx++,
        TextureAddress(ImageBody(f_SparkImage)),
        G_IM_FMT_I,
        SPARK_IMAGE_SIZE,
        SPARK_IMAGE_SIZE,
        0,
        G_TX_CLAMP,
        G_TX_CLAMP,
        G_TX_NOMASK,
        G_TX_NOMASK,
        G_TX_NOLOD,
        G_TX_NOLOD
    );
    gDPPipeSync(gfx++);
    for (i = 0; i != SPARK_COUNT; i++) {
        if (f_SparkLives[i] != 0) {
            burstIndex = f_SparkBursts[i];
            f_SparkOffsets[i][AXIS_X] += f_SparkVelocities[i][AXIS_X];
            f_SparkOffsets[i][AXIS_Y] += f_SparkVelocities[i][AXIS_Y];
            f_SparkVelocities[i][AXIS_X] *= SPARK_DRAG;
            f_SparkVelocities[i][AXIS_Y] *= SPARK_DRAG;
            f_SparkLives[i]--;
            if (burstShown[burstIndex] == SPARK_BURST_SHOWN) {
                rotation[AXIS_X] = 0;
                rotation[AXIS_Y] = 0;
                rotation[AXIS_Z] = f_SparkAngles[i];
                translation[AXIS_X] = (f_SparkOffsets[i][AXIS_X] * burstScales[burstIndex]) +
                    burstPoints[burstIndex][AXIS_X] - (SCREEN_WIDTH / 2);
                translation[AXIS_Y] = (f_SparkOffsets[i][AXIS_Y] * burstScales[burstIndex]) -
                    burstPoints[burstIndex][AXIS_Y] + (SCREEN_HEIGHT / 2);
                translation[AXIS_Z] = SPARK_MODEL_Z;
                scale[AXIS_X] = burstScales[burstIndex] * SPARK_MODEL_SCALE;
                scale[AXIS_Y] = burstScales[burstIndex] * SPARK_MODEL_SCALE;
                scale[AXIS_Z] = burstScales[burstIndex] * SPARK_MODEL_SCALE;
                if (f_SparkKinds[i] == SPARK_KIND_IMPACT) {
                    BuildTransformMatrix(matrix, rotation, translation, scale);
                    ConvertMatrixToFixed(matrix, &f_SparkMatrices[g_MatrixBufferIndex][i]);
                }

                if (f_SparkKinds[i] == SPARK_KIND_FLAGSTICK &&
                    IsSparkCoordinateInRange(burstPoints[burstIndex][AXIS_X]) &&
                    IsSparkCoordinateInRange(burstPoints[burstIndex][AXIS_Y])) {
                    left = (f_SparkOffsets[i][AXIS_X] * burstScales[burstIndex]) +
                        burstPoints[burstIndex][AXIS_X];
                    top = (f_SparkOffsets[i][AXIS_Y] * burstScales[burstIndex]) +
                        burstPoints[burstIndex][AXIS_Y];
                    gSPScisTextureRectangle(
                        gfx++,
                        QuarterPixels(left - burstHalfSizes[burstIndex]),
                        QuarterPixels(top - burstHalfSizes[burstIndex]),
                        QuarterPixels(left + burstHalfSizes[burstIndex]),
                        QuarterPixels(top + burstHalfSizes[burstIndex]),
                        G_TX_RENDERTILE,
                        0,
                        0,
                        burstTextureSteps[burstIndex],
                        burstTextureSteps[burstIndex]
                    );
                }
            }
        }
    }

    gDPPipeSync(gfx++);
    gDPPipeSync(gfx++);
    gDPSetAlphaCompare(gfx++, G_AC_NONE);
    gDPPipeSync(gfx++);
    gDPSetRenderMode(gfx++, G_RM_ZB_XLU_SURF, G_RM_ZB_CLD_SURF2);
    gSPTexture(gfx++, TEXTURE_SCALE_HALF, TEXTURE_SCALE_HALF, 0, G_TX_RENDERTILE, G_OFF);
    gSPClearGeometryMode(gfx++, ALL_GEOMETRY_MODES);
    gSPSetGeometryMode(gfx++, G_SHADE | G_SHADING_SMOOTH);
    gDPSetPrimColor(gfx++, 0, 0, 255, 255, 255, OPAQUE_ALPHA);
    gDPSetCombineLERP(
        gfx++,
        PRIMITIVE,
        0,
        SHADE,
        0,
        0,
        0,
        0,
        SHADE,
        PRIMITIVE,
        0,
        SHADE,
        0,
        0,
        0,
        0,
        SHADE
    );
    gDPPipeSync(gfx++);
    gDPSetDepthSource(gfx++, G_ZS_PRIM);
    gDPPipeSync(gfx++);
    gSPMatrix(
        gfx++,
        PhysicalAddress(&g_ScreenOrthoMatrix),
        G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION
    );
    for (i = 0; i != SPARK_COUNT; i++) {
        if (f_SparkKinds[i] == SPARK_KIND_IMPACT &&
            burstShown[f_SparkBursts[i]] == SPARK_BURST_SHOWN) {
            gDPSetPrimDepth(gfx++, burstPoints[f_SparkBursts[i]][2], 0);
            if (f_SparkLives[i] != 0) {
                gSPMatrix(
                    gfx++,
                    PhysicalAddress(&f_SparkMatrices[g_MatrixBufferIndex][i]),
                    G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW
                );
                gSPVertex(gfx++, f_SparkVertices, TRIANGLE_VERTEX_COUNT, 0);
                gSP1Triangle(gfx++, 0, 1, 2, 0);
            }
        }
    }

    gDPPipeSync(gfx++);
    gDPPipeSync(gfx++);
    gDPSetDepthSource(gfx++, G_ZS_PIXEL);
    gDPPipeSync(gfx++);
    for (i = 0; i != SPARK_BURST_COUNT; i++) {
        if (f_SparkBurstTimers[i] == 0) {
            f_SparkBurstAges[i] = NO_SPARK_BURST;
        }
        else {
            f_SparkBurstTimers[i]--;
        }
    }

    *displayListHead = gfx;
}

// Does nothing, as do the two routines after it. Only the last
// is called, by the round HUD while the shot effects module is loaded.
void FirstUnusedShotEffectsStub(void) {
}

void SecondUnusedShotEffectsStub(void) {
}

void DrawShotEffectsHud(Gfx **displayListHead UNUSED) {
}

// Starts the trail of a swing of the given kind, recording the path of the
// club through the swing's next frames, or with SWING_TRAIL_KIND_CLEAR stops it
// at once. Any other kind lets the trail fade out quickly.
void StartSwingTrail(SwingTrailKind kind) {
    f32 outerSamples[AXIS_COUNT][SWING_TRAIL_SAMPLES_MAX];
    f32 innerSamples[AXIS_COUNT][SWING_TRAIL_SAMPLES_MAX];
    Vec3 point;
    s32 i;
    f32 position;

    if (kind == SWING_TRAIL_KIND_CLEAR) {
        f_SwingTrailState = SWING_TRAIL_NONE;
    }
    else if (kind == SWING_TRAIL_KIND_POWER_SHOT || kind == SWING_TRAIL_KIND_NORMAL_SHOT) {
        f_SwingTrailState = SWING_TRAIL_SHOWN;
        f_SwingTrailHead = 0;
        f_SwingTrailPathIndex = 0;
        f_SwingTrailAlpha = SWING_TRAIL_FULL_ALPHA;
        f_SwingTrailLength = 0;
        f_SwingTrailKind = kind;
        if (kind == SWING_TRAIL_KIND_POWER_SHOT) {
            f_SwingTrailSampleCount = POWER_SHOT_SWING_TRAIL_SAMPLES;
        }
        else {
            f_SwingTrailSampleCount = NORMAL_SHOT_SWING_TRAIL_SAMPLES;
        }

        for (i = 0; i != f_SwingTrailSampleCount; i++) {
            GetCharacterPointPosition(0, SWING_TRAIL_OUTER_POINT, point);
            outerSamples[AXIS_X][i] = point[AXIS_X];
            outerSamples[AXIS_Y][i] = point[AXIS_Y];
            outerSamples[AXIS_Z][i] = point[AXIS_Z];
            GetCharacterPointPosition(0, SWING_TRAIL_INNER_POINT, point);
            innerSamples[AXIS_X][i] = point[AXIS_X];
            innerSamples[AXIS_Y][i] = point[AXIS_Y];
            innerSamples[AXIS_Z][i] = point[AXIS_Z];
            AnimateCharacterInSameCopy(0);
        }

        // Rewinds the swing to where it was
        SetAnimationSpeed(0, -f_SwingTrailSampleCount);
        AnimateCharacterInSameCopy(0);
        SetAnimationSpeed(0, 1.0f);
        position = 0.0f;
        f_SwingTrailPathLength =
            (f_SwingTrailSampleCount * SWING_TRAIL_STEPS_PER_SAMPLE) - SWING_TRAIL_UNREACHED_STEPS;
        for (i = 0; i != f_SwingTrailPathLength; i++) {
            f_SwingTrailOuterPath[i][AXIS_X] = InterpolateHermite(outerSamples[AXIS_X], position);
            f_SwingTrailOuterPath[i][AXIS_Y] = InterpolateHermite(outerSamples[AXIS_Y], position);
            f_SwingTrailOuterPath[i][AXIS_Z] = InterpolateHermite(outerSamples[AXIS_Z], position);
            f_SwingTrailInnerPath[i][AXIS_X] = InterpolateHermite(innerSamples[AXIS_X], position);
            f_SwingTrailInnerPath[i][AXIS_Y] = InterpolateHermite(innerSamples[AXIS_Y], position);
            f_SwingTrailInnerPath[i][AXIS_Z] = InterpolateHermite(innerSamples[AXIS_Z], position);
            position += 1.0f / SWING_TRAIL_STEPS_PER_SAMPLE;
        }

        for (i = 0; i != SWING_TRAIL_MATRIX_COUNT; i++) {
            guTranslate(
                &f_SwingTrailMatrices[i][SWING_TRAIL_OUTER_EDGE],
                f_SwingTrailOuterPath[0][AXIS_X],
                f_SwingTrailOuterPath[0][AXIS_Y],
                f_SwingTrailOuterPath[0][AXIS_Z]
            );
            guTranslate(
                &f_SwingTrailMatrices[i][SWING_TRAIL_INNER_EDGE],
                f_SwingTrailInnerPath[0][AXIS_X],
                f_SwingTrailInnerPath[0][AXIS_Y],
                f_SwingTrailInnerPath[0][AXIS_Z]
            );
        }
    }
    else if (f_SwingTrailState == SWING_TRAIL_SHOWN) {
        f_SwingTrailState = SWING_TRAIL_FADING;
    }
}

// Advances the swing trail two steps along its path and draws it as a
// ribbon between the club's two points, fading towards its tail.
void DrawSwingTrail(Gfx **displayListHead, CameraMatrices *matrices) {
    Vec3 outerPoint;
    Vec3 innerPoint;
    Mat4 projection;
    s32 step;
    s32 segment;
    Gfx *gfx = *displayListHead;
    s32 textureStep;

    // Loads the matrices and vertices of the trail's newest segments, from
    // first to last, and sets their alpha and texture coordinates.
    void LoadSwingTrailSegments(s32 first, s32 last, s32 increment) {
        last += increment;
        for (step = first; step != last; step += increment) {
            s32 matrixIndex = (f_SwingTrailHead + segment) % SWING_TRAIL_MATRIX_COUNT;
            s32 alpha;
            f32 nearness;
            f32 fade;

            gSPMatrix(
                gfx++,
                PhysicalAddress(&f_SwingTrailMatrices[matrixIndex][SWING_TRAIL_OUTER_EDGE]),
                G_MTX_PUSH | G_MTX_MUL | G_MTX_MODELVIEW
            );
            gSPVertex(
                gfx++,
                &f_SwingTrailVertices[SWING_TRAIL_OUTER_EDGE],
                1,
                RibbonSlot(step, SWING_TRAIL_OUTER_EDGE)
            );
            gSPPopMatrix(gfx++, G_MTX_MODELVIEW);
            gSPMatrix(
                gfx++,
                PhysicalAddress(&f_SwingTrailMatrices[matrixIndex][SWING_TRAIL_INNER_EDGE]),
                G_MTX_PUSH | G_MTX_MUL | G_MTX_MODELVIEW
            );
            gSPVertex(
                gfx++,
                &f_SwingTrailVertices[SWING_TRAIL_INNER_EDGE],
                1,
                RibbonSlot(step, SWING_TRAIL_INNER_EDGE)
            );
            gSPPopMatrix(gfx++, G_MTX_MODELVIEW);

            // Fades the segments towards the tail of the trail
            nearness = (SWING_TRAIL_SEGMENTS - segment) / (f32)SWING_TRAIL_FULL_ALPHA;
            fade = f_SwingTrailAlpha * nearness / SWING_TRAIL_SEGMENTS;
            alpha = fade * SWING_TRAIL_HEAD_ALPHA;
            gSPModifyVertex(
                gfx++,
                RibbonSlot(step, SWING_TRAIL_OUTER_EDGE),
                G_MWO_POINT_RGBA,
                RgbaColor(0xFF, 0xFF, 0xFF, 0)
            );
            if (alpha > OPAQUE_ALPHA) {
                alpha = OPAQUE_ALPHA;
            }

            gSPModifyVertex(
                gfx++,
                RibbonSlot(step, SWING_TRAIL_INNER_EDGE),
                G_MWO_POINT_RGBA,
                RgbaColor(0xFF, 0xFF, 0xFF, alpha)
            );
            gSPModifyVertex(
                gfx++,
                RibbonSlot(step, SWING_TRAIL_OUTER_EDGE),
                G_MWO_POINT_ST,
                TextureCoordinateWord(
                    textureStep * segment - 1,
                    TexelCoordinate(SWING_TRAIL_IMAGE_HEIGHT)
                )
            );
            gSPModifyVertex(
                gfx++,
                RibbonSlot(step, SWING_TRAIL_INNER_EDGE),
                G_MWO_POINT_ST,
                TextureCoordinateWord(textureStep * segment - 1, 0)
            );
            segment++;
        }

        for (step = 0; step != SWING_TRAIL_SEGMENTS; step++) {
            gSP2Triangles(
                gfx++,
                RibbonSlot(step, SWING_TRAIL_OUTER_EDGE),
                NextRibbonSlot(step, SWING_TRAIL_OUTER_EDGE),
                RibbonSlot(step, SWING_TRAIL_INNER_EDGE),
                0,
                NextRibbonSlot(step, SWING_TRAIL_OUTER_EDGE),
                NextRibbonSlot(step, SWING_TRAIL_INNER_EDGE),
                RibbonSlot(step, SWING_TRAIL_INNER_EDGE),
                0
            );
        }
    }

    if (f_SwingTrailState == SWING_TRAIL_NONE) {
        return;
    }

    f_SwingTrailAlpha = (f_SwingTrailState == SWING_TRAIL_FADING) ?
        f_SwingTrailAlpha - SWING_TRAIL_FADING_ALPHA_STEP :
        f_SwingTrailAlpha - SWING_TRAIL_SHOWN_ALPHA_STEP;
    if (f_SwingTrailAlpha < 0) {
        f_SwingTrailState = SWING_TRAIL_NONE;
        return;
    }

    step = 0;
    while (TRUE) {
        f_SwingTrailPathIndex++;
        if (f_SwingTrailPathIndex > f_SwingTrailPathLength - 1) {
            f_SwingTrailPathIndex = f_SwingTrailPathLength - 1;
            GetCharacterPointPosition(0, SWING_TRAIL_OUTER_POINT, outerPoint);
            GetCharacterPointPosition(0, SWING_TRAIL_INNER_POINT, innerPoint);
            guTranslate(
                &f_SwingTrailMatrices[f_SwingTrailHead][SWING_TRAIL_OUTER_EDGE],
                outerPoint[AXIS_X],
                outerPoint[AXIS_Y],
                outerPoint[AXIS_Z]
            );
            guTranslate(
                &f_SwingTrailMatrices[f_SwingTrailHead][SWING_TRAIL_INNER_EDGE],
                innerPoint[AXIS_X],
                innerPoint[AXIS_Y],
                innerPoint[AXIS_Z]
            );
        }
        else {
            guTranslate(
                &f_SwingTrailMatrices[f_SwingTrailHead][SWING_TRAIL_OUTER_EDGE],
                f_SwingTrailOuterPath[f_SwingTrailPathIndex][AXIS_X],
                f_SwingTrailOuterPath[f_SwingTrailPathIndex][AXIS_Y],
                f_SwingTrailOuterPath[f_SwingTrailPathIndex][AXIS_Z]
            );
            guTranslate(
                &f_SwingTrailMatrices[f_SwingTrailHead][SWING_TRAIL_INNER_EDGE],
                f_SwingTrailInnerPath[f_SwingTrailPathIndex][AXIS_X],
                f_SwingTrailInnerPath[f_SwingTrailPathIndex][AXIS_Y],
                f_SwingTrailInnerPath[f_SwingTrailPathIndex][AXIS_Z]
            );
        }

        f_SwingTrailLength++;
        if (f_SwingTrailLength > SWING_TRAIL_SEGMENTS - 1) {
            f_SwingTrailLength = SWING_TRAIL_SEGMENTS - 1;
        }

        textureStep = SWING_TRAIL_TEXTURE_LENGTH / f_SwingTrailLength;
        if (step == 1) {
            break;
        }

        f_SwingTrailHead--;
        if (f_SwingTrailHead < 0) {
            f_SwingTrailHead = 1;
            f_SwingTrailHead = SWING_TRAIL_MATRIX_COUNT - f_SwingTrailHead;
        }

        step++;
    }

    gDPPipeSync(gfx++);
    gDPPipeSync(gfx++);
    gDPSetCycleType(gfx++, G_CYC_1CYCLE);
    gDPPipeSync(gfx++);
    gDPPipeSync(gfx++);
    gDPSetAlphaCompare(gfx++, G_AC_THRESHOLD);
    gDPPipeSync(gfx++);
    gDPSetAlphaDither(gfx++, G_AD_PATTERN);
    gDPSetBlendColor(gfx++, 0xFF, 0xFF, 0xFF, 0x01);
    gDPPipeSync(gfx++);
    gDPSetTexturePersp(gfx++, G_TP_PERSP);
    gDPPipeSync(gfx++);
    gDPSetRenderMode(gfx++, G_RM_AA_ZB_XLU_SURF, G_RM_AA_ZB_XLU_SURF2);
    gSPTexture(gfx++, TEXTURE_SCALE_HALF, TEXTURE_SCALE_HALF, 0, G_TX_RENDERTILE, G_ON);
    gDPPipeSync(gfx++);
    gDPSetTextureLUT(gfx++, G_TT_RGBA16);
    gDPLoadTLUT_pal256(gfx++, TextureAddress(ImagePalette(f_SwingTrailImage)));
    gDPLoadTextureBlock(
        gfx++,
        TextureAddress(LargeImageTexels(f_SwingTrailImage)),
        G_IM_FMT_CI,
        G_IM_SIZ_8b,
        SWING_TRAIL_IMAGE_WIDTH,
        SWING_TRAIL_IMAGE_HEIGHT,
        0,
        G_TX_NOMIRROR | G_TX_WRAP,
        G_TX_NOMIRROR | G_TX_WRAP,
        G_TX_NOMASK,
        G_TX_NOMASK,
        G_TX_NOLOD,
        G_TX_NOLOD
    );
    if (f_SwingTrailKind == SWING_TRAIL_KIND_POWER_SHOT) {
        gDPSetCombineLERP(
            gfx++,
            0,
            0,
            0,
            TEXEL0,
            TEXEL0,
            0,
            SHADE,
            0,
            0,
            0,
            0,
            TEXEL0,
            TEXEL0,
            0,
            SHADE,
            0
        );
    }
    else {
        gDPSetCombineMode(gfx++, G_CC_SHADE, G_CC_SHADE);
    }

    gDPPipeSync(gfx++);
    gDPSetTextureFilter(gfx++, G_TF_BILERP);
    gSPLoadGeometryMode(gfx++, 0);
    gSPSetGeometryMode(gfx++, G_ZBUFFER | G_SHADE | G_SHADING_SMOOTH);
    gDPSetEnvColor(gfx++, 0xFF, 0x7F, 0x00, OPAQUE_ALPHA);
    gDPSetPrimColor(gfx++, 0, 0, 0xFF, 0xFF, 0x00, f_SwingTrailAlpha);

    // Draws the trail a little nearer than it is, so that the club does not hide
    // it
    guMtxL2F(projection, &matrices->projection);
    projection[3][2] -= 2.0f;
    guMtxF2L(projection, &f_SwingTrailProjections[g_DrawBufferIndex]);
    segment = 0;
    gSPMatrix(
        gfx++,
        &f_SwingTrailProjections[g_DrawBufferIndex],
        G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION
    );
    gSPMatrix(
        gfx++,
        PhysicalAddress(&f_SwingTrailOrigin),
        G_MTX_PUSH | G_MTX_MUL | G_MTX_MODELVIEW
    );
    LoadSwingTrailSegments(0, SWING_TRAIL_SEGMENTS, 1);
    gSPPopMatrix(gfx++, G_MTX_MODELVIEW);
    gDPPipeSync(gfx++);
    gSPMatrix(gfx++, &matrices->projection, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    gDPPipeSync(gfx++);
    gDPSetCycleType(gfx++, G_CYC_1CYCLE);
    gDPPipeSync(gfx++);
    f_SwingTrailHead--;
    if (f_SwingTrailHead < 0) {
        f_SwingTrailHead = SWING_TRAIL_MATRIX_COUNT - 1;
    }

    *displayListHead = gfx;
}
