// host's motion filter with synthetic SDL readings: no SDL, controller or game.
//
// A simulated pad: its true up vector (the world's up in its frame) turns with the true rotation, the accelerometer
// reads it (times G), and the gyroscope reads the true rotation plus an offset (its bias) and noise (a tiny one, a
// real sensor's, so no two readings repeat; or a hand's tremor).
#include <cmath>

#include "host/media/host_Motion.h"
#include "test_harness.h"

using host::media::MotionFilter;
using nn::test::g_Failures;

namespace {

constexpr float kGravity = 9.80665f, kTurn = 6.28318531f;

float su[3];          // the true up, in the pad's frame
float offset[3];      // the gyroscope's bias
float tremor;         // the noise's size, rad/s (each axis, uniform)
float anoise;         // the accelerometer's, G (each axis, uniform; 0: a real sensor's least)
unsigned rng = 1;
float noise() {
    rng = rng * 1664525u + 1013904223u;
    return ((float)(rng >> 8) / 16777216.0f * 2 - 1);
}

void pose(float x, float y, float z) {
    const float n = sqrtf(x * x + y * y + z * z);
    su[0] = x / n, su[1] = y / n, su[2] = z / n;
}
#define FLAT 0, 1, 0        // face up on a table: gravity's reaction on SDL's +Y
#define UPRIGHT 0, 0, -1    // held upright, face to the player: the top (SDL's -Z) up

// the true rotation (gx, gy, gz) rad/s for seconds, read every dt
void run_dt(MotionFilter *m, float gx, float gy, float gz, float seconds, float dt, float sens_h, float sens_v,
                   int inv_h, int inv_v) {
    const int n = (int)lroundf(seconds / dt);
    for (int i = 0; i < n; i++) {
        const float w[3] = {gx, gy, gz};
        const float an = (anoise > 0 ? anoise * kGravity : 1e-5f);
        const float a[3] = {su[0] * kGravity + an * noise(), su[1] * kGravity + an * noise(),
                            su[2] * kGravity + an * noise()};
        float g[3];
        for (int k = 0; k < 3; k++) g[k] = w[k] + offset[k] + (tremor > 0 ? tremor : 1e-6f) * noise();
        m->Update(a, g, dt, {sens_h * (inv_h ? -1 : 1), sens_v * (inv_v ? -1 : 1)});
        // the truth turns: a world vector seen from a frame turning at w turns the other way
        for (int s = 0; s < 10; s++) {
            const float h = dt / 10;
            const float p[3] = {su[0] + (-w[1] * su[2] + w[2] * su[1]) * h, su[1] + (-w[2] * su[0] + w[0] * su[2]) * h,
                                su[2] + (-w[0] * su[1] + w[1] * su[0]) * h};
            pose(p[0], p[1], p[2]);
        }
    }
}
void run(MotionFilter *m, float gx, float gy, float gz, float seconds, float sens_h, float sens_v, int inv_h,
                int inv_v) {
    run_dt(m, gx, gy, gz, seconds, 0.004f, sens_h, sens_v, inv_h, inv_v);
}
void start(MotionFilter *m, float x, float y, float z) {   // a fresh filter, the pad at rest, no bias or tremor
    m->Reset();
    pose(x, y, z);
    offset[0] = offset[1] = offset[2] = 0;
    tremor = 0, anoise = 0;
}

float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void same_direction(const MotionFilter *a, const MotionFilter *b, double tol) {
    for (int i = 0; i < 9; i++) NN_TEST_NEAR(a->GetState().direction[i], b->GetState().direction[i], tol);
}

}  // namespace

int main() {
    MotionFilter m, n;

    // before any reading: a pad lying still, face up
    m.Reset();
    NN_TEST_NEAR(m.GetState().accel[2], -1, 1e-6);
    NN_TEST_NEAR(m.GetState().direction[0] + m.GetState().direction[4] + m.GetState().direction[8], 3, 1e-6);

    // lying face up: (0, 0, -1) G in the Switch's frame, no rate, the direction the identity
    start(&m, FLAT);
    run(&m, 0, 0, 0, 1, 1, 1, 0, 0);
    NN_TEST_NEAR(m.GetState().accel[0], 0, 1e-3);
    NN_TEST_NEAR(m.GetState().accel[1], 0, 1e-3);
    NN_TEST_NEAR(m.GetState().accel[2], -1, 1e-3);
    NN_TEST_NEAR(m.GetState().gyro[0] + m.GetState().gyro[1] + m.GetState().gyro[2], 0, 1e-6);
    NN_TEST_NEAR(m.GetState().direction[0] + m.GetState().direction[4] + m.GetState().direction[8], 3, 0.01);

    // the Switch's frame and units (Eden's sdl_driver.cpp): a turn about SDL's +Y (the pad flat, turning left) at one
    // turn a second is +1 in z; about SDL's +X (the front up), +1 in x; held upright, SDL's -Z up, -Z is +y
    start(&m, FLAT);
    run(&m, 0, 0, 0, 0.2f, 1, 1, 0, 0);
    run(&m, 0, kTurn, 0, 0.05f, 1, 1, 0, 0);
    NN_TEST_NEAR(m.GetState().gyro[2], 1, 1e-3);
    NN_TEST_NEAR(m.GetState().gyro[0], 0, 1e-3);
    start(&m, FLAT);
    run(&m, 0, 0, 0, 0.2f, 1, 1, 0, 0);
    run(&m, kTurn, 0, 0, 0.02f, 1, 1, 0, 0);
    NN_TEST_NEAR(m.GetState().gyro[0], 1, 0.02);
    start(&m, UPRIGHT);
    run(&m, 0, 0, 0, 0.2f, 1, 1, 0, 0);
    NN_TEST_NEAR(m.GetState().accel[1], -1, 1e-3);
    run(&m, 0, 0, -kTurn, 0.05f, 1, 1, 0, 0);
    NN_TEST_NEAR(m.GetState().gyro[1], 1, 1e-3);

    // the rotation is the angular velocity summed: half a second at a quarter turn a second about +z is 0.125
    start(&m, FLAT);
    run(&m, 0, 0, 0, 0.2f, 1, 1, 0, 0);
    run(&m, 0, kTurn / 4, 0, 0.5f, 1, 1, 0, 0);
    NN_TEST_NEAR(m.GetState().rotation[2], 0.125, 3e-3);

    // how the pad is held when the filter starts does not matter: started flat and then tilted 0.7 rad nose up, or
    // started there, the direction is the same (Link-22's start-pose case: the console's orientation follows gravity)
    start(&m, FLAT);
    run(&m, 0, 0, 0, 0.5f, 1, 1, 0, 0);
    run(&m, 1, 0, 0, 0.7f, 1, 1, 0, 0);
    run(&m, 0, 0, 0, 2, 1, 1, 0, 0);
    start(&n, su[0], su[1], su[2]);
    run(&n, 0, 0, 0, 2.5f, 1, 1, 0, 0);
    same_direction(&m, &n, 0.03);
    // ... rolled 40 degrees and pitched 0.6 at the start, then levelled: the same as a level start in that pose
    start(&m, 0, cosf(0.6f), -sinf(0.6f));
    {
        const float c = cosf(0.7f), sn = sinf(0.7f), x = su[0] * c - su[1] * sn, y = su[0] * sn + su[1] * c;
        pose(x, y, su[2]);
    }
    run(&m, 0, 0, 0, 0.5f, 1, 1, 0, 0);
    for (int i = 0; i < 80 && fabsf(su[0]) > 0.01f; i++) run(&m, 0, 0, su[0] > 0 ? -0.5236f : 0.5236f, 0.02f, 1, 1, 0, 0);
    run(&m, 0, 0, 0, 2, 1, 1, 0, 0);
    start(&n, su[0], su[1], su[2]);
    run(&n, 0, 0, 0, 2.5f, 1, 1, 0, 0);
    // (the tilt agrees: the gravity each matrix implies; the heading about the vertical is the gyro's own, as on the
    // console, so compare the matrices' third columns, the world's vertical seen from the pad)
    {
        const float a3[3] = {m.GetState().direction[2], m.GetState().direction[5], m.GetState().direction[8]};
        const float b3[3] = {n.GetState().direction[2], n.GetState().direction[5], n.GetState().direction[8]};
        NN_TEST_NEAR(dot3(a3, b3), 1, 2e-3);
    }

    // the gyroscope's resting rate is learned on a table and taken off
    start(&m, FLAT);
    offset[0] = 0.012f, offset[1] = -0.008f, offset[2] = 0.010f;
    run(&m, 0, 0, 0, 4, 1, 1, 0, 0);
    NN_TEST_NEAR(m.GetBias().rate[0], 0.012 / kTurn, 2e-4);
    NN_TEST_NEAR(m.GetBias().rate[2], -0.008 / kTurn, 2e-4);   // (SDL's y is the Switch's z)
    NN_TEST_NEAR(m.GetState().gyro[0] + m.GetState().gyro[1] + m.GetState().gyro[2], 0, 1e-6);
    // ... a large one too, and a noisier sensor's (0.0067 rad/s and 5 mG on each axis)
    start(&m, FLAT);
    offset[1] = 0.2f;
    run(&m, 0, 0, 0, 4, 1, 1, 0, 0);
    NN_TEST_NEAR(m.GetBias().rate[2], 0.2 / kTurn, 2e-4);
    start(&m, FLAT);
    offset[1] = 0.02f, tremor = 0.0116f, anoise = 0.0087f;
    run(&m, 0, 0, 0, 6, 1, 1, 0, 0);
    NN_TEST_NEAR(m.GetBias().rate[2], 0.02 / kTurn, 4e-4);
    // ... but a slow turn in the hand (tremor) is aim, and a steady machine pitch is not stillness: neither is learned
    start(&m, FLAT);
    run(&m, 0, 0, 0, 1, 1, 1, 0, 0);
    tremor = 0.03f;
    run(&m, 0, 0.0524f, 0, 2, 1, 1, 0, 0);
    NN_TEST_NEAR(m.GetBias().rate[2], 0, 2e-4);
    start(&m, FLAT);
    run(&m, 0.2f, 0, 0, 3, 1, 1, 0, 0);
    NN_TEST_NEAR(m.GetBias().rate[0], 0, 2e-4);

    // under the console's zero-drift threshold (0.007 turns a second) a rate counts as none
    start(&m, FLAT);
    run(&m, 0, 0, 0, 0.2f, 1, 1, 0, 0);
    run(&m, 0, 0.03f, 0, 0.1f, 1, 1, 0, 0);
    NN_TEST_NEAR(m.GetState().gyro[2], 0, 1e-6);

    // the Motion deadzone row: Low (the console's tight mode) lets a 0.005 turns/s turn through, Standard does not,
    // High (loose) also drops 0.008
    start(&m, FLAT);
    run(&m, 0, 0, 0, 0.2f, 1, 1, 0, 0);
    m.SetThreshold(MotionFilter::kThresholdTight);
    run(&m, 0, 0.03f, 0, 0.1f, 1, 1, 0, 0);
    NN_TEST_NEAR(m.GetState().gyro[2], 0.03 / kTurn, 1e-4);
    m.SetThreshold(MotionFilter::kThresholdLoose);
    run(&m, 0, 0.05f, 0, 0.1f, 1, 1, 0, 0);
    NN_TEST_NEAR(m.GetState().gyro[2], 0, 1e-6);
    m.SetThreshold(0);

    // the sensitivities and the inverts: the turn (about the world's up) and the tilt (the rest) each scaled
    start(&m, FLAT);
    run(&m, 0, 0, 0, 0.3f, 1, 1, 0, 0);
    run(&m, 0, kTurn, 0, 0.05f, 2, 0.5f, 0, 0);
    NN_TEST_NEAR(m.GetState().gyro[2], 2, 0.01);
    run(&m, 0, kTurn, 0, 0.05f, 1, 1, 1, 0);
    NN_TEST_NEAR(m.GetState().gyro[2], -1, 0.01);
    start(&m, FLAT);
    run(&m, 0, 0, 0, 0.3f, 1, 1, 0, 0);
    run(&m, kTurn, 0, 0, 0.01f, 3, 0.5f, 0, 0);
    NN_TEST_NEAR(m.GetState().gyro[0], 0.5, 0.02);
    NN_TEST_NEAR(m.GetState().gyro[2], 0, 0.01);
    run(&m, kTurn, 0, 0, 0.01f, 1, 1, 0, 1);
    NN_TEST_NEAR(m.GetState().gyro[0], -1, 0.03);

    // ... and the orientation keeps a scaled or inverted tilt while held: 0.5 rad nose up at 200% stays at 1.0 for 3 s,
    // and inverted at -0.5 (the gravity pull acts on the real filter only; hckrman101). Compared against the matrix of
    // a pad really tilted that far, at 100%
    for (int c = 0; c < 2; c++) {
        const float sens = c ? 1.0f : 2.0f, want = c ? -0.5f : 1.0f;
        start(&m, FLAT);
        run(&m, 0, 0, 0, 0.5f, 1, sens, 0, c);
        run(&m, 1, 0, 0, 0.5f, 1, sens, 0, c);
        run(&m, 0, 0, 0, 3, 1, sens, 0, c);
        start(&n, FLAT);
        run(&n, 0, 0, 0, 0.5f, 1, 1, 0, 0);
        run(&n, want > 0 ? 1.0f : -1.0f, 0, 0, fabsf(want), 1, 1, 0, 0);
        run(&n, 0, 0, 0, 3, 1, 1, 0, 0);
        same_direction(&m, &n, 0.04);
    }

    // a scaled turn while tilted keeps the handed-out orientation upright (the scaling in the world's frame,
    // hckrman101): 0.5 rad nose up at 200% (1.0 out), then a quarter turn about the vertical at 200% (a half turn out):
    // the world's up seen from the pad, its third column, is still a real 1.0 rad tilt's
    start(&m, FLAT);
    run(&m, 0, 0, 0, 0.5f, 2, 2, 0, 0);
    run(&m, 1, 0, 0, 0.5f, 2, 2, 0, 0);
    {   // (the quarter turn: about the world's up, seen from the pad)
        const float u[3] = {su[0], su[1], su[2]};
        run(&m, u[0] * 1.5708f, u[1] * 1.5708f, u[2] * 1.5708f, 1, 2, 2, 0, 0);
    }
    run(&m, 0, 0, 0, 1, 2, 2, 0, 0);
    start(&n, FLAT);
    run(&n, 0, 0, 0, 0.5f, 1, 1, 0, 0);
    run(&n, 1, 0, 0, 1, 1, 1, 0, 0);
    run(&n, 0, 0, 0, 1.5f, 1, 1, 0, 0);
    {
        const float a3[3] = {m.GetState().direction[2], m.GetState().direction[5], m.GetState().direction[8]};
        const float b3[3] = {n.GetState().direction[2], n.GetState().direction[5], n.GetState().direction[8]};
        NN_TEST_NEAR(dot3(a3, b3), 1, 2e-3);
    }

    // a repeat of the last reading is no reading (its time goes into the next), and a stall is no step
    start(&m, FLAT);
    run(&m, 0, 0, 0, 0.2f, 1, 1, 0, 0);
    {
        const float a[3] = {0, kGravity, 0}, g0[3] = {0, 0, 0}, g1[3] = {0, kTurn, 0};
        NN_TEST_NEAR(m.Update(a, g0, 0.004f, {1, 1}), 1, 0);
        NN_TEST_NEAR(m.Update(a, g0, 0.004f, {1, 1}), 0, 0);
        const float r0 = m.GetState().rotation[2];
        NN_TEST_NEAR(m.Update(a, g1, 0.004f, {1, 1}), 1, 0);
        NN_TEST_NEAR(m.GetState().rotation[2] - r0, 0.008, 2e-4);
        const float r1 = m.GetState().rotation[2];
        m.Update(a, g0, 1.0f, {1, 1});
        NN_TEST_NEAR(m.GetState().rotation[2], r1, 1e-6);
    }

    return g_Failures != 0;
}
