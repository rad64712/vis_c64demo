/* What the disco ball needs to know about the background, so its light falls on it. */
#ifndef DISCO_H
#define DISCO_H

/* Call before drawing it. */
enum { DISCO_WALL, DISCO_FLOOR, DISCO_FUNNEL, DISCO_ROOFS,
       DISCO_PARTY, /* a small one over the dance floor, with someone under it */
       DISCO_PLACES };
void disco_set_place(int place);
/* For the test: where the ball is on the screen now. */
void disco_middle(float *x, float *y);

/* A round spot of light that lies on the background, as it looks on the screen. */
typedef struct { float x, y, w, h; } Spot;

/* On the floor. across, away: tiles from the middle and from us. */
int floor_spot(float across, float away, float size, Spot *out);

/* On the wormhole's funnel. Both return 0 if the spot cannot be seen. */
int wormhole_spot(float radius, float angle, float size, Spot *out);
/* Turns the pulsar down while the ball hangs over it. */
void wormhole_dim(int on);

#endif
