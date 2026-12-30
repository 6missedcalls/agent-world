#include "island_style.hpp"
#include "raymath.h"

#include <algorithm>
#include <cmath>

namespace agent_world {
namespace {
constexpr Color col(unsigned n) {
    return {static_cast<unsigned char>(n >> 16), static_cast<unsigned char>(n >> 8), static_cast<unsigned char>(n),
            255};
}
constexpr unsigned peach = 0xffba71, sun = 0xffdb81, ivory = 0xfff0cd, cyan = 0x69f9ff, pink = 0xff508e,
                   blue = 0x738aff, berry = 0xc7306d, ink = 0x242044, navy = 0x34315b, wood = 0x91523d,
                   honey = 0xcf7c4e, bark = 0x603346, green = 0x50b979, mint = 0x83e1a3;
float frac(float v) {
    return v - std::floor(v);
}
float rand1(int n) {
    unsigned a = n * 2654435761u;
    a ^= a >> 15;
    a *= 2340973519u;
    return (a % 1973u) / 1973.f;
}

// All coordinates below are relative to a single project. Keep the common
// workstations and transfer lane open for the existing movement planner.
struct Stage {
    Vector3 origin;
    float clock;
    bool city;
    void box(float x, float y, float z, float w, float h, float d, unsigned c) {
        draw_voxel_box({origin.x + x - w * .5f, origin.y + y, origin.z + z - d * .5f}, {w, h, d}, col(c));
    }
    void heart(float x, float y, float z, float u, unsigned c) {
        for (int i = 0; i < 5; i++) {
            const char* row[] = {"0110110", "1111111", "0111110", "0011100", "0001000"};
            for (int k = 0; k < 7; k++)
                if (row[i][k] == '1')
                    box(x + (k - 3) * u, y + (4 - i) * u, z, u, u, u, c);
        }
    }
    void plant(float x, float y, float z, float s, bool bloom = false) {
        box(x, y, z, .42f * s, .36f * s, .42f * s, honey);
        box(x, y + .28f * s, z, .5f * s, .12f * s, .5f * s, 0xf1a362);
        for (int n = 0; n < 7; n++) {
            float a = n * 2.4f;
            box(x + .18f * s * std::sin(a), y + .39f * s, z + .2f * s * std::cos(a), .19f * s,
                (n == 0 ? .5f : .12f + .047f * n) * s, .18f * s, (n % 2 ? green : mint));
        }
        if (bloom)
            box(x, y + .86f * s, z, .2f * s, .15f * s, .2f * s, 0xff7fa8);
    }
    void base() {
        bool tok = city;
        for (int i = 0; i < 4; i++) {
            float h = 9.55f - i * .75f;
            box(0, -.63f - .41f * i, 0, h, .425f, h, i % 2 ? 0x39375f : 0x4d426a);
        }
        for (int side = 0; side < 4; side++)
            for (int ix = 0; ix < 17; ix++) {
                float x = (ix - 8) * .51f, z = 4.4f - .16f * rand1(ix + side);
                float deep = .35f + rand1(side * 17 + ix) * 1.02f;
                box(side % 2 == 0 ? x : (side == 1 ? z : -z), -.45f - deep, side % 2 ? (x) : (side == 0 ? z : -z),
                    .51f, deep, .51f, ix % 2 ? 0x51436e : 0x73608b);
                if (ix % 3 == 1)
                    box(side % 2 == 0 ? x : (side == 1 ? z + .27f : -z - .27f), -.33f - deep * .8f,
                        side % 2 ? x : (side == 0 ? z + .27f : -z - .27f), side % 2 ? .04f : .25f, .19f,
                        side % 2 ? .25f : .04f, tok ? (ix % 2 ? cyan : pink) : sun);
            }
        box(0, -.42f, 0, 9.7f, .28f, 9.7f, tok ? 0x363663 : wood);
        box(0, -.23f, 0, 9.73f, .055f, 9.73f, tok ? 0xcb65ed : peach);
        box(0, -.16f, 0, 9.67f, .155f, 9.67f, tok ? 0x161936 : bark);
        if (tok) {
            for (int j = 0; j < 12; j++)
                for (int i = 0; i < 12; i++) {
                    unsigned wet[] = {0x3f4776, 0x454579, 0x454979, 0x444775, 0x4e4a7e};
                    box((i - 5.5f) * .8f, -.02f, (j - 5.5f) * .8f, .785f, .02f, .785f,
                        wet[(i * 67 + j * 103) % 5]);
                }
            for (int i = -3; i <= 3; i++)
                box(i * .88f, .009f, 3.12f, .55f, .018f, 2.02f, 0xb4c5ee);
            for (int i = 0; i < 96; i++) {
                bool red = i % 3 == 0;
                float x = red ? -3.26f : (i % 3 == 2 ? .45f : 3.42f);
                float z = rand1(7 * i + 24) * 6.f - 1.6f;
                box(x + rand1(11 * i + 35) * 1.63f - .815f, .007f, z, .08f + rand1(i) * .44f, .004f, .04f,
                    red          ? 0xc85396
                    : i % 3 == 2 ? 0x8864ae
                                 : 0x568ac3);
            }
            for (int i = 0; i < 9; i++) {
                float u = frac(clock * .68f + i * .32f);
                float x = -4.f + rand1(i + 43) * 8, z = rand1(i + 76) * 5.8f - 1.5f;
                if (u < .75f)
                    for (int j = 0; j < 6; j++)
                        box(x + u * .34f * std::cos(j * PI / 3), .033f, z + u * .34f * std::sin(j * PI / 3), .066f,
                            .009f, .026f, 0xaaa1d9);
            }
        } else {
            unsigned planks[] = {0xb2664a, 0xc47751, 0xae6046, 0xb96c4e, 0xba7457};
            for (int j = 0; j < 22; j++) {
                float x = -4.81f;
                int ix = j;
                while (x < 4.795f) {
                    float w1 = std::min(4.81f - x, 1.74f + 1.65f * rand1(++ix * 17 + j * 3));
                    box(x + w1 * .5f, -.03f, (j - 10.5f) * .437f, w1 - .022f, .03f, .416f,
                        planks[(ix * 21 + j) % 5]);
                    x += w1;
                }
            }
            box(-.1f, .003f, .45f, 4.77f, .004f, 3.1f, 0x973b53);
            box(-.1f, .008f, .45f, 4.6f, .004f, 2.95f, peach);
            box(-.1f, .013f, .45f, 4.51f, .004f, 2.84f, 0xb84c5d);
            for (int n = -5; n <= 5; n++)
                box(n * .36f, .018f, 1.7f, .13f, .008f, .087f, 0xea956b);
        }
    }
    void bulb(float x, float y, float z, float s) {
        box(x, y, z, .32f * s, .4f * s, .32f * s, 0xffae50);
        box(x, y + .05f * s, z, .34f * s, .26f * s, .34f * s, 0xffec9e);
        box(x, y + .4f * s, z, .39f * s, .085f * s, .39f * s, bark);
        box(x, y - .07f * s, z, .37f * s, .07f * s, .37f * s, bark);
    }
    void hanging(float x, float z, float top) {
        for (int i = 0; i < 9; i++) {
            float n = rand1(i + int(x * 73));
            float w = x + i * .19f;
            box(w, top, z, .23f, .18f, .24f, i % 2 ? green : mint);
            if (n > .38f)
                for (int j = 0; j < int(n * 6); j++)
                    box(w + .04f * std::sin(j), top - .14f * j, z + .08f, .14f, .165f, .14f,
                        (j + i) % 2 ? 0x3b905d : 0x65b750);
        }
    }
    void cafe() {
        for (int side : {-1, 1}) {
            float x = side * 4.54f;
            box(x, .01f, 0, .11f, .54f, 8.85f, wood);
            box(x, .54f, 0, .2f, .12f, 9.02f, peach);
            for (int n = -2; n <= 2; n++) {
                box(x, .04f, n * 2.15f, .25f, .7f, .23f, bark);
                bulb(x, .77f, n * 2.15f, .85f);
            }
        }
        box(0, 0, -4.37f, 8.7f, 4.15f, .35f, bark);
        for (int i = 0; i < 6; i++) {
            float x = (i - 2.5f) * 1.34f;
            box(x, 1.04f, -4.14f, 1.24f, 2.81f, .14f, 0x463e77);
            for (int j = 0; j < 4; j++) {
                float h = .7f + rand1(i * 11 + j) * 1.45f;
                box(x + j * .29f - .45f, 1.06f, -4.045f, .267f, h, .04f, 0x292952);
                for (int k = 0; k < 5; k++)
                    if (.35f * k < h - .12f)
                        box(x + j * .29f - .45f, 1.18f + .35f * k, -4.005f, .103f, .11f, .03f,
                            (i + j + k) % 3 ? 0x80669c : peach);
            }
            for (int j = 0; j < 7; j++)
                box(x + rand1(i * 19 + j) * 1.07f - .55f, 1.14f + 2.49f * frac(rand1(i + j) - clock * .34f),
                    -3.966f, .014f, .16f, .02f, 0xa88abe);
        }
        box(0, 2.72f, -3.95f, 8.36f, .077f, .084f, wood);
        box(0, 3.96f, -3.79f, 9.14f, .23f, 1.73f, wood);
        for (int i = 0; i < 24; i++)
            box((i - 11.5f) * .39f, 4.18f, -3.8f, .378f, .12f, 1.91f, i % 2 ? 0x9b5044 : 0xb55f49);
        for (int side : {-1, 1})
            box(side * 4.18f, 0, -3.37f, .26f, 4.11f, .32f, 0x733a35);
        for (int j = -2; j <= 2; j++) {
            box(j * 1.67f, 3.64f, -2.98f, .045f, .44f, .045f, bark);
            bulb(j * 1.67f, 3.29f, -2.98f, 1);
        }
        hanging(-4.5f, -2.8f, 4.27f);
        hanging(2.68f, -2.8f, 4.27f);
        box(0, 0, -2.93f, 7.96f, 1.04f, 1.12f, bark);
        for (int i = 0; i < 23; i++)
            box((i - 11) * .34f, .11f, -2.333f, .303f, .8f, .09f, i % 2 ? 0xa85b42 : 0x924933);
        box(0, 1.03f, -2.9f, 8.09f, .16f, 1.39f, 0xdf955c);
        box(-.26f, .17f, -2.197f, 1.33f, .79f, .09f, 0x266359);
        heart(-.26f, .33f, -2.11f, .092f, sun);
        // Record deck, speaker, books and espresso machine.
        box(-2.53f, 1.19f, -2.84f, 1.55f, .26f, 1.24f, 0x512941);
        for (int k = 0; k < 13; k++)
            box(-2.53f, 1.45f, -2.84f + (k - 6) * .081f,
                .17f + std::sqrt(std::max(0.f, 1 - (k - 6) * (k - 6) / 36.f)) * .88f, .063f, .085f, 0x221932);
        box(-2.53f, 1.52f, -2.84f, .33f, .034f, .33f, pink);
        box(-2.53f + .32f * std::cos(clock * 2), 1.526f, -2.84f + .32f * std::sin(clock * 2), .09f, .02f, .085f,
            ivory);
        box(-2.02f, 1.55f, -2.93f, .056f, .051f, .64f, sun);
        for (int i = 0; i < 7; i++) {
            unsigned colors[] = {green, peach, berry, blue, ivory, mint, pink};
            box(-1.46f + i * .137f, 1.19f, -3.17f, .129f, .57f + rand1(i) * .28f, .49f, colors[i]);
            box(-1.46f + i * .137f, 1.37f, -2.92f, .134f, .047f, .03f, ivory);
        }
        box(2.48f, 1.19f, -2.97f, 1.43f, 1.04f, .81f, 0x468a84);
        box(2.48f, 1.27f, -2.5f, 1.38f, .65f, .27f, ink);
        box(2.48f, 1.85f, -2.41f, 1.57f, .31f, .34f, 0xb4ddd3);
        for (int sx : {-1, 1}) {
            box(2.48f + sx * .38f, 1.93f, -2.22f, .16f, .16f, .04f, 0xff9350);
            box(2.48f + sx * .38f, 1.29f, -2.16f, .23f, .24f, .22f, ivory);
        }
        plant(.51f, 1.19f, -2.86f, 1.1f, true);
        plant(3.68f, 1.19f, -2.86f, .89f);
        // Cherry blossom canopy.
        box(-3.97f, 0, -1.24f, .31f, 2.96f, .35f, bark);
        for (int i = 0; i < 28; i++) {
            float x = rand1(i * 131) - .55f, z = rand1(i * 117) - .45f;
            box(-4.f + 2.5f * x, 2.37f + rand1(i) * .92f - .49f * (x * x + z * z), -1.34f + 2.15f * z, .77f, .57f,
                .82f, i % 3 == 0 ? 0xff9ebc : (i % 3 == 1 ? 0xe37299 : 0xffbad5));
            if (i % 2 == 0)
                box(-3.91f + 2 * x, 2.59f * frac(rand1(i * 5) - clock * .11f), 1.3f * z, .092f, .054f, .092f,
                    0xffb5c9);
        }
        for (int i = 0; i < 5; i++)
            plant(3.99f, 0, 3.3f - i * .69f, .68f + .24f * rand1(i), i % 2);
        for (int i = 0; i < 4; i++)
            plant(-4.06f + i * .53f, 0, 4.03f, .76f, i % 2);
        // A curled-up fox beside the record crates.
        const auto old = origin;
        origin = Vector3Add(origin, {1.03f, 0, .61f});
        float breath = .013f * std::sin(clock * 2.3f);
        box(2.09f, 0, 3.11f, 1.86f, .16f, 1.23f, bark);
        box(2.09f, .16f, 3.11f, 1.78f, .14f, 1.19f, 0xee9565);
        box(2.26f, .28f, 3.06f, 1.05f, .48f + breath, .79f, 0xe06b39);
        box(1.81f, .32f, 3.27f, .72f, .58f + breath, .59f, 0xf88a47);
        box(1.81f, .33f, 3.58f, .66f, .217f, .083f, ivory);
        for (int l : {-1, 1}) {
            box(1.81f + l * .195f, .598f + breath, 3.583f, .114f, .042f, .035f, ink);
            box(1.81f + l * .248f, .87f + breath, 3.15f, .215f, .171f, .19f, 0xd16444);
            box(1.81f + l * .269f, .992f + breath, 3.15f, .127f, .107f, .177f, 0x8b4746);
        }
        box(1.81f, .471f, 3.642f, .096f, .083f, .08f, ink);
        box(2.51f, .28f, 3.486f, .58f, .31f, .35f, 0xff9d45);
        box(2.223f, .298f, 3.58f, .23f, .228f, .27f, ivory);
        origin = old;
        hanging(-4.47f, 4.82f, .06f);
        hanging(2.51f, 4.82f, .06f);
    }
    void tower(float x, float z, float w, float y, unsigned light) {
        box(x, .01f, z, w, y, 1.84f, 0x302852);
        for (float a = .46f; a < y - .42f; a += .67f) {
            for (int k = 0; k < 4; k++)
                box(x + (.29f * k - .44f) * w, a, z + .954f, w * .18f, .36f, .084f,
                    rand1(int(a * 17) + k) < .38f ? light : 0x504477);
            box(x, a - .15f, z, w + .17f, .09f, 2.07f, 0x252445);
            box(x + w * .5f + .03f, a, z, .092f, .27f, 1.35f, 0x7f65aa);
        }
        box(x, y, z, w + .12f, .1f, 1.98f, light);
        box(x, y + .1f, z, w * .76f, .44f, .98f, 0x584774);
        box(x + .36f, y + .34f, z, .06f, .91f, .06f, 0x614369);
        box(x + .36f, y + 1.22f, z, .109f, .129f, .109f, pink);
    }
    void tokyo() {
        tower(-3.47f, -3.6f, 2.21f, 4.46f, pink);
        tower(-1.28f, -3.65f, 2.01f, 3.61f, peach);
        tower(.52f, -3.71f, 1.43f, 2.4f, cyan);
        tower(2.25f, -3.58f, 1.77f, 4.94f, 0x988bff);
        tower(3.8f, -3.51f, 1.27f, 3.47f, sun);
        box(-2.47f, 0, -2.1f, 3.97f, 2.41f, 1.68f, 0x4a395f);
        for (int i = 0; i < 3; i++) {
            float x = -3.65f + i * 1.14f;
            box(x, .18f, -1.239f, 1.04f, 1.87f, .133f, i < 2 ? 0xffc473 : 0x9c6896);
            if (i < 2) {
                for (int k = 0; k < 3; k++) {
                    for (int a = 0; a < 4; a++)
                        box(x - .38f + .25f * a, .52f + k * .4f, -1.111f, .16f, .21f, .14f,
                            (a + k) % 2 ? 0xff8546 : ivory);
                    box(x, .45f + k * .4f, -1.108f, 1, .083f, .21f, wood);
                }
            } else {
                box(x, .79f, -1.145f, .8f, 1.09f, .12f, 0xffb376);
                box(x + .28f, .56f, -1.04f, .066f, .53f, .112f, ink);
            }
        }
        for (int i = 0; i < 14; i++)
            draw_block(Vector3Add(origin, {-4.39f + .295f * i, 2.19f, -.96f}), {.3f, .14f, .85f},
                       col(i % 2 ? 0xffeff0 : 0xf04d89), 0, .36f);
        box(-2.48f, 2.33f, -1.28f, 4.17f, .42f, .28f, cyan);
        box(-2.48f, 2.49f, -1.123f, 4.11f, .14f, .055f, pink);
        box(-3.4f, 2.78f, -1.87f, 1.67f, 1.36f, .22f, 0x411c5e);
        heart(-3.4f, 3, -1.68f, .172f, 0xff52a9);
        box(1.77f, 2.6f, -2.43f, 1.33f, 1.75f, .3f, 0x1a255b);
        for (int i = 0; i < 5; i++)
            box(1.77f + .205f * (i - 2), 3.51f - .15f * std::abs(i - 2), -2.21f, .165f,
                .22f + .19f * std::abs(i - 2), .18f, cyan);
        for (int s : {-1, 1})
            box(1.77f + .47f * s, 2.93f, -2.205f, .257f, .5f, .175f, cyan);
        for (int i = 0; i < 2; i++) {
            float x = 2.16f + 1.5f * i;
            unsigned c = i ? pink : cyan;
            box(x, .02f, -1.89f, 1.39f, 2.16f, 1.12f, i ? 0xc03374 : 0x5a76bb);
            box(x, .99f, -1.286f, 1.22f, 1.07f, .197f, 0xffeed5);
            box(x, 1.95f, -1.159f, 1.19f, .09f, .09f, c);
            for (int j = 0; j < 3; j++) {
                box(x, 1.07f + j * .296f, -1.16f, 1.17f, .057f, .135f, 0x545a99);
                for (int a = 0; a < 5; a++)
                    box(x - .45f + a * .226f, 1.12f + j * .296f, -1.139f, .142f, .194f, .16f,
                        (j + i + a) % 3 == 0 ? 0x429db9 : ((j + a) % 2 ? 0xff6d7e : 0xf8ad46));
            }
            box(x, .29f, -1.29f, .92f, .36f, .17f, ink);
            box(x + .37f, .69f, -1.29f, .27f, .14f, .18f, c);
        }
        for (int i = 0; i < 4; i++)
            box(4.51f, .015f, .49f + 1.22f * i, .12f, .82f, .12f, ink);
        for (float y : {.31f, .72f})
            box(4.51f, y, 2.35f, .104f, .065f, 3.87f, y > .4f ? 0x8f83db : ink);
        for (float x : {-4.3f, 4.21f}) {
            box(x, .01f, -.52f, .124f, 4.42f, .14f, 0x272041);
            box(x, 3.56f, -.52f, .69f, .15f, .21f, navy);
            box(x, 3.32f, -.48f, .37f, .23f, .28f, x < 0 ? pink : cyan);
        }
        for (int j = 0; j < 2; j++)
            for (int i = 0; i < 57; i++) {
                float f = i / 56.f;
                box(-4.26f + 8.49f * f, 4.28f - .21f * j - std::sin(f * PI) * (.72f + j * .2f), -.51f + j * .07f,
                    .16f, .047f, .04f, 0x1e1e40);
            }
        for (int i = 0; i < 4; i++)
            plant(-4.14f, .01f, .3f + i * .67f, .7f, i % 2 == 0);
        for (int i = 0; i < 2; i++) {
            float x = -3.97f + .6f * i;
            box(x, 0, 4.12f, .24f, .67f, .24f, 0x63559d);
            box(x, .48f, 4.12f, .245f, .124f, .242f, pink);
        }
    }
    void desk(float x, float z) {
        const auto edge = city ? cyan : peach;
        box(x, .02f, z, 1.27f, .53f, .68f, city ? navy : wood);
        box(x, .55f, z, 1.35f, .086f, .74f, city ? 0x817fe1 : honey);
        box(x, .64f, z - .13f, .71f, .03f, .28f, ink);
        box(x, .67f, z + .23f, .73f, .39f, .06f, ink);
        box(x, .77f, z + .27f, .31f, .056f, .034f, edge);
        box(x - .53f, .64f, z + .13f, .052f, .39f, .052f, ink);
        box(x - .53f, 1.03f, z + .13f, .33f, .18f, .34f, city ? 0x593598 : 0x27644c);
        box(x - .53f, .98f, z + .13f, .28f, .069f, .28f, city ? cyan : ivory);
    }
    void drink(Vector3 p, bool report) {
        if (report) {
            box(p.x, p.y, p.z, .8f, .053f, .54f, ivory);
            for (int i = 0; i < 3; i++)
                box(p.x + .23f, p.y + .056f, p.z + .065f * i, .18f, .012f, .028f, wood);
        }
        box(p.x - .09f, p.y + .054f, p.z, .32f, .26f, .32f, ivory);
        box(p.x - .09f, p.y + .32f, p.z, .247f, .024f, .247f, 0x5e2f34);
        box(p.x + .118f, p.y + .11f, p.z, .12f, .137f, .1f, peach);
        float u = frac(clock * .55f);
        heart(p.x - .08f, p.y + .43f + .58f * u, p.z, .053f * std::sin(u * PI), 0xff8f98);
    }
    void package(Vector3 p) {
        if (!city) {
            drink(p, true);
            return;
        }
        box(p.x, p.y, p.z, .63f, .51f, .5f, 0x6e58c4);
        box(p.x, p.y + .45f, p.z, .69f, .12f, .56f, cyan);
        box(p.x, p.y, p.z, .146f, .59f, .577f, pink);
    }
    void umbrella(Vector3 p, float t) {
        const float rad = 1.58f * std::clamp(std::min(t, 2.55f - t) * 3.f, 0.f, 1.f);
        if (rad <= 0)
            return;
        box(p.x, .64f, p.z, .052f, 1.78f, .052f, ivory);
        for (int j = 0; j <= 5; j++) {
            float r = rad * (1 - j * .136f);
            for (int n = -8; n <= 8; n++) {
                float span = std::sqrt(std::max(0.f, 1.04f - n * n / 64.f));
                draw_voxel_box(Vector3Add(origin, {p.x + r * (n - .5f) / 8, 1.96f + j * .1f, p.z - span * r}),
                               {r * .125f, .041f, span * r * 2}, Color{151, 229, 255, 85});
            }
            for (int a = 0; a < 8; a++)
                box(p.x + r * std::sin(a * PI * .25f), 1.96f + j * .1f, p.z + r * std::cos(a * PI * .25f), .076f,
                    .115f, .076f, 0x97cced);
        }
        box(p.x, 2.51f, p.z, .12f, .13f, .12f, pink);
    }

    void activity(const PlotMotion& motion) {
        const auto& cast = motion.cast();
        for (const auto& actor : cast) {
            const auto& pose = actor.pose;
            const auto hands =
                Vector3Scale(Vector3Add(hand_position(pose, false), hand_position(pose, true)), .5f);
            auto p = pose.position;
            if (actor.routine == Routine::operate) {
                draw_block(Vector3Add(origin, hands), Vector3Scale({.63f, .08f, .4f}, pose.scale),
                           col(city ? cyan : ivory), pose.yaw, .26f);
            } else if (actor.routine == Routine::read) {
                drink(Vector3Add(hands, {0, -.09f, 0}), false);
            } else if (actor.routine == Routine::smoke) {
                draw_smoke_break(origin, pose, actor.phase, col(peach), col(ivory));
            } else if (actor.routine == Routine::companion || actor.routine == Routine::celebrate) {
                heart(p.x, p.y + pose.scale * 1.86f, p.z, .057f * pose.scale, city ? cyan : pink);
            } else if (actor.routine == Routine::attention) {
                box(p.x, p.y + 1.81f * pose.scale, p.z, .115f, .22f, .115f, peach);
                box(p.x, p.y + 1.66f * pose.scale, p.z, .115f, .11f, .115f, peach);
            }
            if (actor.greeting == Greeting::cookies && actor.phase < 2.06f) {
                auto h = hand_position(pose, actor.on_left);
                box(h.x, h.y, h.z + .08f, .30f, .25f, .12f, 0xfeb259);
                for (float dx : {-.084f, .046f})
                    box(h.x + dx, h.y + .06f + (dx > 0 ? .076f : 0), h.z + .15f, .06f, .061f, .04f, bark);
            }
            if (!actor.on_left || actor.greeting == Greeting::wave)
                continue;
            if (actor.greeting == Greeting::umbrella)
                umbrella({.13f + .05f * std::sin(clock * 3), 0, 1.97f}, actor.phase);
            if ((actor.greeting == Greeting::high_five || actor.greeting == Greeting::retry) &&
                actor.phase > 1.55f && actor.phase < 1.9f) {
                auto h = hand_position(pose, true);
                for (int i = 0; i < 7; i++) {
                    float angle = i * 2 * PI / 7, r = .22f + (actor.phase - 1.55f) * 1.22f;
                    box(h.x + r * std::sin(angle), h.y + r * std::cos(angle), h.z + .1f, .07f, .08f, .07f,
                        i % 2 ? sun : ivory);
                }
            }
        }
        for (const auto& note : motion.notes()) {
            auto to =
                std::find_if(cast.begin(), cast.end(), [&](const Performer& a) { return a.key == note.receiver; });
            if (to == cast.end())
                continue;
            float u = std::clamp(float(clock - note.started) / 1.25f, 0.f, 1.f);
            auto p = Vector3Lerp({note.origin.x, 1, note.origin.y}, hand_position(to->pose, false), u);
            p.y += 4.4f * u * (1 - u);
            package(p);
        }
        auto parcel = motion.parcel();
        if (parcel.source >= 0) {
            const auto at = [&](int i) {
                auto& a = cast[i].pose;
                return Vector3Scale(Vector3Add(hand_position(a, true), hand_position(a, false)), .5f);
            };
            float u = parcel.flight;
            auto p = Vector3Lerp(at(parcel.source), at(parcel.target), u);
            p.y += .07f + u * (1.f - u) * .56f;
            package(p);
        }
    }
};
template <bool tok> void night_sky(int width, int height, double seconds, Vector3) {
    const float clock = static_cast<float>(seconds), W = float(width), H = float(height);
    auto pixel = [](float x, float y, float w, float h, Color color) { DrawRectangleRec({x, y, w, h}, color); };
    int w = int(W), h = int(H);
    DrawRectangleGradientV(0, 0, w, h, col(tok ? 0x10132e : 0x211c42), col(tok ? 0x4e3479 : 0x805080));
    for (int i = 0; i < 132; i++) {
        float b = rand1(i * 7) * W, y = rand1(i * 19) * H * .8f;
        Color star = ColorAlpha(col(0xfff0dc), .4f + .27f * std::sin(clock * .8f + i));
        if (i % 13 == 0)
            pixel(b, y, 3, 3, star);
        else
            pixel(b, y, 2, 2, star);
    }
    int moonx = .82f * W, moony = .225f * H;
    for (int j = 1; j < 5; j++)
        DrawCircleV({float(moonx), float(moony)}, 40 + 12 * j, ColorAlpha(col(0xffbea5), .065f));
    for (int i = -12; i <= 12; i++) {
        int wd = (int)std::sqrt(156 - i * i) * 3;
        if (!tok || i < 3 || i % 3)
            pixel(moonx - wd, moony + i * 3, wd * 2, 3, col(tok ? (i < 0 ? 0xff94ab : 0xff668d) : 0xffdda3));
    }
    for (int layer = 0; layer < 3; layer++) {
        float x = -30;
        int n = 0;
        while (x < W) {
            int i = n++ + layer * 128;
            float w1 = 32 + int(rand1(11 * i + 23) * 64),
                  y = H * (.63f + .13f * layer - (tok ? .39f : .23f) * rand1(i * 3 + 8));
            unsigned shade = layer == 0   ? (tok ? 0x443479 : 0x644878)
                             : layer == 1 ? (tok ? 0x2b2a5a : 0x413562)
                                          : (tok ? 0x181b3d : 0x272345);
            pixel(x, y, w1 + 1, H - y + 1, col(shade));
            pixel(x + 5, y - 9, w1 * .54f, 11, col(shade));
            if (i % 4 == 0) {
                pixel(x + 13, y - 36, 2, 36, col(shade));
                pixel(x + 12, y - 37, 4, 4, col(pink));
            }
            for (int j = 0; j < 16; j++)
                for (int k = 0; k < int((w1 - 9) / 11); k++)
                    if (rand1(i * 1171 + j * 4 + k) > .56f) {
                        pixel(
                            x + 6 + k * 11, y + 9 + j * 17, 5, 7,
                            ColorAlpha(col(tok ? ((k + i) % 3 ? 0x9684e2 : cyan) : (k % 2 ? 0xffba82 : 0xaea1ef)),
                                       .13f + .32f * rand1(i + j)));
                    }
            x += w1;
        }
    }
    DrawRectangleGradientV(0, h / 2, w, h / 2, ColorAlpha(col(ink), 0), ColorAlpha(col(0x100f29), .83f));
}

template <bool city> void scenery(Vector3 center, std::size_t, bool selected, bool active, double time) {
    Stage set{center, float(time), city};
    set.base();
    if (city)
        set.tokyo();
    else
        set.cafe();
    set.desk(-2.76f, .87f);
    set.desk(.02f, .16f);
    set.desk(2.52f, .19f);
    if (selected || active) {
        for (int side : {-1, 1})
            set.box(side * 4.82f, -.29f, 0, .11f, .13f, 9.65f, city ? cyan : sun);
        set.box(0, -.29f, 4.82f, 9.65f, .13f, .11f, city ? cyan : sun);
    }
}
template <bool city>
void props(const PlotMotion& motion, Vector3 center, const std::vector<const Agent*>&, double time) {
    Stage{center, float(time), city}.activity(motion);
}
void type_at_desk(Performer& actor, float t) {
    if (actor.routine != Routine::build && actor.routine != Routine::plan && actor.routine != Routine::study)
        return;
    auto& p = actor.pose;
    p.left_arm = .92f + .31f * std::sin(9 * t);
    p.right_arm = 1.12f - .31f * std::sin(9 * t);
    p.nod = .10f + .08f * std::sin(3 * t);
    p.stride = .16f * std::sin(6 * t);
}
} // namespace

const SceneStyle& cafe_style() {
    static const SceneStyle style{"Cozy Lo-fi Café",
                                  night_sky<false>,
                                  scenery<false>,
                                  props<false>,
                                  {2.75f, type_at_desk, Greeting::cookies}};
    return style;
}

const SceneStyle& tokyo_style() {
    static const SceneStyle style{
        "Tokyo Nights", night_sky<true>, scenery<true>, props<true>, {2.95f, type_at_desk, Greeting::umbrella}};
    return style;
}
} // namespace agent_world
