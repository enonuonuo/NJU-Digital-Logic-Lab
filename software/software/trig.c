#include "trig.h"

/* sin(0 degrees) through sin(90 degrees), rounded to signed Q16.16. */
static const int sine_table[91] = {
    0, 1144, 2287, 3430, 4572, 5712, 6850,
    7987, 9121, 10252, 11380, 12505, 13626, 14742,
    15855, 16962, 18064, 19161, 20252, 21336, 22415,
    23486, 24550, 25607, 26656, 27697, 28729, 29753,
    30767, 31772, 32768, 33754, 34729, 35693, 36647,
    37590, 38521, 39441, 40348, 41243, 42126, 42995,
    43852, 44695, 45525, 46341, 47143, 47930, 48703,
    49461, 50203, 50931, 51643, 52339, 53020, 53684,
    54332, 54963, 55578, 56175, 56756, 57319, 57865,
    58393, 58903, 59396, 59870, 60326, 60764, 61183,
    61584, 61966, 62328, 62672, 62997, 63303, 63589,
    63856, 64104, 64332, 64540, 64729, 64898, 65048,
    65177, 65287, 65376, 65446, 65496, 65526, 65536
};

static int normalize_angle(int angle)
{
    int normalized = angle % TRIG_FULL_CIRCLE;

    if (normalized < 0)
        normalized += TRIG_FULL_CIRCLE;

    return normalized;
}

static int sine_normalized(int angle)
{
    int quadrant = angle / TRIG_QUADRANT;
    int phase = angle % TRIG_QUADRANT;
    int index;
    int fraction;
    int sample;

    if ((quadrant & 1) != 0)
        phase = TRIG_QUADRANT - phase;

    index = phase >> 16;
    if (index >= 90) {
        sample = sine_table[90];
    } else {
        fraction = phase & 0xffff;
        sample = sine_table[index] +
                 (int)(((long long)(sine_table[index + 1] -
                                    sine_table[index]) * fraction) >> 16);
    }

    return quadrant >= 2 ? -sample : sample;
}

int trig_sin(int angle_degrees_q16)
{
    return sine_normalized(normalize_angle(angle_degrees_q16));
}

int trig_cos(int angle_degrees_q16)
{
    int normalized = normalize_angle(angle_degrees_q16) + TRIG_QUADRANT;

    if (normalized >= TRIG_FULL_CIRCLE)
        normalized -= TRIG_FULL_CIRCLE;

    return sine_normalized(normalized);
}

struct trig_test_vector {
    int angle;
    int sine;
    int cosine;
};

int trig_selftest(void)
{
    static const struct trig_test_vector vectors[] = {
        {-360 * TRIG_Q16_ONE, 0, TRIG_Q16_ONE},
        {-270 * TRIG_Q16_ONE, TRIG_Q16_ONE, 0},
        {-180 * TRIG_Q16_ONE, 0, -TRIG_Q16_ONE},
        {-90 * TRIG_Q16_ONE, -TRIG_Q16_ONE, 0},
        {0, 0, TRIG_Q16_ONE},
        {30 * TRIG_Q16_ONE, 32768, 56756},
        {45 * TRIG_Q16_ONE, 46341, 46341},
        {60 * TRIG_Q16_ONE, 56756, 32768},
        {90 * TRIG_Q16_ONE, TRIG_Q16_ONE, 0},
        {135 * TRIG_Q16_ONE, 46341, -46341},
        {180 * TRIG_Q16_ONE, 0, -TRIG_Q16_ONE},
        {225 * TRIG_Q16_ONE, -46341, -46341},
        {270 * TRIG_Q16_ONE, -TRIG_Q16_ONE, 0},
        {315 * TRIG_Q16_ONE, -46341, 46341},
        {360 * TRIG_Q16_ONE, 0, TRIG_Q16_ONE},
        {450 * TRIG_Q16_ONE, TRIG_Q16_ONE, 0}
    };
    unsigned int index;

    for (index = 0; index < sizeof(vectors) / sizeof(vectors[0]); index++) {
        if (trig_sin(vectors[index].angle) != vectors[index].sine)
            return (int)(index * 2u + 1u);
        if (trig_cos(vectors[index].angle) != vectors[index].cosine)
            return (int)(index * 2u + 2u);
    }

    return 0;
}
