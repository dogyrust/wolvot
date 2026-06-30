#pragma once
// ============================================================
// constants.h — Rocket League constants matching Python util/common_values.py
// ============================================================

#include <array>

namespace wolvot {

// Field dimensions
constexpr float SIDE_WALL_X     = 4096.f;
constexpr float BACK_WALL_Y     = 5120.f;
constexpr float CEILING_Z       = 2044.f;
constexpr float BACK_NET_Y      = 6000.f;
constexpr float GOAL_HEIGHT     = 642.775f;
constexpr float GRAVITY_Z       = -650.f;
constexpr float BALL_RADIUS     = 92.75f;
constexpr float BALL_MAX_SPEED  = 6000.f;
constexpr float CAR_MAX_SPEED   = 2300.f;
constexpr float SUPERSONIC_THRESHOLD = 2200.f;
constexpr float CAR_MAX_ANG_VEL = 5.5f;

// Normalization coefficients (must match obs.py)
constexpr float POS_COEF     = 1.f / 5000.f;
constexpr float VEL_COEF     = 1.f / 2300.f;
constexpr float ANG_VEL_COEF = 1.f / 3.f;

// Teams
constexpr int BLUE_TEAM   = 0;
constexpr int ORANGE_TEAM = 1;

// Obs / action dims
constexpr int OBS_SIZE    = 109;
constexpr int ACTION_DIM  = 8;
constexpr int TICK_SKIP   = 8;

// 34 boost pad locations (x, y, z) — same order as Python
constexpr int BOOST_LOCATIONS_AMOUNT = 34;

constexpr float BOOST_LOCATIONS[BOOST_LOCATIONS_AMOUNT][3] = {
    {    0.f, -4240.f, 70.f},
    {-1792.f, -4184.f, 70.f},
    { 1792.f, -4184.f, 70.f},
    {-3072.f, -4096.f, 73.f},
    { 3072.f, -4096.f, 73.f},
    { -940.f, -3308.f, 70.f},
    {  940.f, -3308.f, 70.f},
    {    0.f, -2816.f, 70.f},
    {-3584.f, -2484.f, 70.f},
    { 3584.f, -2484.f, 70.f},
    {-1788.f, -2300.f, 70.f},
    { 1788.f, -2300.f, 70.f},
    {-2048.f, -1036.f, 70.f},
    {    0.f, -1024.f, 70.f},
    { 2048.f, -1036.f, 70.f},
    {-3584.f,     0.f, 73.f},
    {-1024.f,     0.f, 70.f},
    { 1024.f,     0.f, 70.f},
    { 3584.f,     0.f, 73.f},
    {-2048.f,  1036.f, 70.f},
    {    0.f,  1024.f, 70.f},
    { 2048.f,  1036.f, 70.f},
    {-1788.f,  2300.f, 70.f},
    { 1788.f,  2300.f, 70.f},
    {-3584.f,  2484.f, 70.f},
    { 3584.f,  2484.f, 70.f},
    {    0.f,  2816.f, 70.f},
    { -940.f,  3310.f, 70.f},
    {  940.f,  3308.f, 70.f},
    {-3072.f,  4096.f, 73.f},
    { 3072.f,  4096.f, 73.f},
    {-1792.f,  4184.f, 70.f},
    { 1792.f,  4184.f, 70.f},
    {    0.f,  4240.f, 70.f},
};

} // namespace wolvot
