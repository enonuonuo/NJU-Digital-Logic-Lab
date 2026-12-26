#ifndef LAB12_TRIG_H
#define LAB12_TRIG_H

#define TRIG_Q16_ONE        65536
#define TRIG_FULL_CIRCLE    (360 * TRIG_Q16_ONE)
#define TRIG_QUADRANT       (90 * TRIG_Q16_ONE)

/* Angles and return values are signed Q16.16 fixed-point numbers. */
int trig_sin(int angle_degrees_q16);
int trig_cos(int angle_degrees_q16);

/* Returns zero on success, otherwise a one-based failing check number. */
int trig_selftest(void);

#endif
