/* Where the dancer dances. */
#ifndef DANCER_H
#define DANCER_H

/* Call before drawing: on a stage of its own, or on the checkerboard. */
enum { DANCER_PODIUM, DANCER_FLOOR, DANCER_PLACES };
void dancer_set_place(int place);
/* 1 in the frame when it lands in the star or the splits, right on the beat. */
int dancer_struck(void);
/* For the test: which move it is, 0 being the one for quiet music; how many pixels a hand was away
** from its pose when the last beat came; and where the hands and feet are on the screen. */
#define DANCER_MOVES 10
int dancer_move(void);
float dancer_missed(void);
void dancer_places(float x[4], float y[4]);

/* Makes the checkerboard a dance floor: it stands still, and its tiles light up in colors. */
void floor_dance(int on);

#endif
