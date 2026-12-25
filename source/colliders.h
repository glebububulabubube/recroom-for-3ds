// Auto-generated collision boxes from model geometry (AABB).
// Room: interior furniture/walls. Center: procedural plaza boxes
// (they mirror addRecCenterProcedural in main.c exactly).
#pragma once

typedef struct { float minX, minY, minZ, maxX, maxY, maxZ; } ColBox;

static const ColBox ROOM_COLLIDERS[] = {
    { 0.734f, 0.027f, -3.206f, 3.219f, 2.531f, -1.785f },
    { 2.016f, 0.029f, 2.160f, 3.395f, 1.837f, 2.619f },
    { 2.045f, 1.220f, 2.125f, 2.693f, 1.396f, 2.590f },
    { 2.045f, 1.030f, 2.125f, 2.705f, 1.209f, 2.590f },
    { 2.045f, 0.661f, 2.125f, 2.693f, 0.835f, 2.590f },
    { 2.045f, 0.400f, 2.125f, 2.702f, 0.649f, 2.590f },
    { -2.647f, 0.017f, 1.616f, -1.890f, 3.406f, 2.093f },
    { -0.035f, 0.049f, -2.439f, 0.935f, 2.712f, -1.963f },
    { -1.105f, 0.025f, 1.833f, -0.356f, 0.815f, 2.561f },
    { 3.333f, 0.835f, -1.695f, 4.381f, 1.512f, -1.356f },
    { -3.155f, 0.465f, 1.202f, -2.145f, 0.977f, 2.265f },
    // dorm room perimeter walls (thin boxes just inside the shell so the eye
    // can't get within the projection near-plane of a wall and see through).
    // The west wall is solid end to end: the Rec Center (and its door) are gone.
    { -5.25f, 0.0f, -3.40f, -4.95f, 2.6f,  2.80f },
    {  4.75f, 0.0f, -3.40f,  5.05f, 2.6f,  2.80f },
    { -5.10f, 0.0f, -3.55f,  4.90f, 2.6f, -3.25f },
    { -5.10f, 0.0f,  2.65f,  4.90f, 2.6f,  2.95f },
};
static const int ROOM_COLLIDER_COUNT = 16;

// Generic bounds for the open procedural places (chill zone, dudes zone,
// play room, memorial, theater): a floor slab the player stands on and four
// perimeter walls just outside so they can't walk out of the world.
// Interior props are solid colliders too (they mirror placeProps in main.c).
static const ColBox CENTER_COLLIDERS[] = {
    { -48.000f, -0.30f, -48.000f,  48.000f,  0.00f,  48.000f },
    { -48.000f,  0.00f,  48.000f,  48.000f,  6.00f,  50.000f },
    { -48.000f,  0.00f, -50.000f,  48.000f,  6.00f, -48.000f },
    { -50.000f,  0.00f, -48.000f, -48.000f,  6.00f,  48.000f },
    {  48.000f,  0.00f, -48.000f,  50.000f,  6.00f,  48.000f },
};
static const int CENTER_COLLIDER_COUNT = 5;

