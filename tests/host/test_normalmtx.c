/* Normals of placed models (scene/normalmtx.c), against the inverse
 * transpose made unit length, as OpenMW's shaders light them. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "scene/normalmtx.h"

static int s_failed;
#define CHECK(x)                                                  \
    do {                                                          \
        if (!(x)) {                                               \
            printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); \
            s_failed++;                                           \
        }                                                         \
    } while (0)

/* A turn about z, then the scale along the model's axes, standing at 7 8 9. */
static void place(float angle, float sx, float sy, float sz, float m[3][4])
{
    float c = cosf(angle), s = sinf(angle);
    float turn[3][3] = { { c, -s, 0 }, { s, c, 0 }, { 0, 0, 1 } }, by[3] = { sx, sy, sz };
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++)
            m[i][k] = turn[i][k] * by[k];
        m[i][3] = 7.0f + (float)i;
    }
}

static void apply(const float m[3][4], const float v[3], float out[3])
{
    for (int i = 0; i < 3; i++)
        out[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2] + m[i][3];
}

static float length(const float v[3])
{
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

static void test_one_scale(void)
{
    for (float scale = 0.1f; scale < 12.0f; scale *= 1.7f) {
        float m[3][4], n[3][4], up[3] = { 0.6f, 0.0f, 0.8f }, got[3];
        place(0.7f, scale, scale, scale, m);
        normal_matrix(m, n);
        apply(n, up, got);
        CHECK(fabsf(length(got) - 1.0f) < 1e-4f);
        CHECK(fabsf(got[0] - 0.6f * cosf(0.7f)) < 1e-4f && fabsf(got[2] - 0.8f) < 1e-4f);
    }
}

/* A race's proportions: a normal stays at right angles to its surface, and
 * near unit length. */
static void test_races(void)
{
    static const float k_races[][2] = { { 0.9f, 1.1f }, { 1.25f, 1.06f }, { 1.35f, 1.05f } };
    for (int r = 0; r < 3; r++) {
        float w = k_races[r][0], h = k_races[r][1], m[3][4], n[3][4];
        place(1.9f, w, w, h, m);
        normal_matrix(m, n);
        for (float a = 0.0f; a < 6.3f; a += 0.1f) {
            float normal[3] = { cosf(a), 0.0f, sinf(a) }, along[3] = { -sinf(a), 0.0f, cosf(a) };
            float got[3], surface[3];
            apply(n, normal, got);
            m[0][3] = m[1][3] = m[2][3] = 0.0f; /* a direction, not a point */
            apply(m, along, surface);
            float across = got[0] * surface[0] + got[1] * surface[1] + got[2] * surface[2];
            CHECK(fabsf(across) < 1e-5f);
            CHECK(fabsf(length(got) - 1.0f) < 0.2f);
        }
    }
}

static void test_flat(void)
{
    float m[3][4], n[3][4];
    memset(m, 0, sizeof m); /* scaled to nothing: no division by zero */
    normal_matrix(m, n);
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 4; k++)
            CHECK(n[i][k] == 0.0f);
}

int main(void)
{
    test_one_scale();
    test_races();
    test_flat();
    if (s_failed)
        return 1;
    printf("normalmtx: all passed\n");
    return 0;
}
