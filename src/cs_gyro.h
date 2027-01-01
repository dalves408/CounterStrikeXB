/* cs_gyro.h -- gyro aiming: cs_gyro.c. */
#ifndef CS_GYRO_H
#define CS_GYRO_H

/* mode: 0 off, 1 always, 2 while zoomed in. sens: percent. invert: turn the other way. */
void cs_gyro_apply(int mode, int sens, int invert_x, int invert_y);
int  cs_gyro_wanted(void);      /* 1: the sensors should run */

/* A sensor's readings, in the held pad's or the upright screen's axes: x to the right, y up, z towards the player.
 * gyro: radians a second, counter-clockwise seen from the axis's end (turning left, tilting up); dt in seconds.
 * accel: metres a second squared, gravity in it (at rest it points up). Any thread. */
void cs_gyro_sample(float x, float y, float z, float dt);
void cs_gyro_accel(float x, float y, float z);

/* The turn since the last call, in degrees (dx to the right, dy up); 0 when there is none. use: 0 drops it (a menu,
 * a pause, Xbox Live). zoomed: the player looks through a scope. The caller divides it by the zoom. */
int  cs_gyro_take(int use, int zoomed, float *dx, float *dy);

#endif
