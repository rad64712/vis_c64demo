/* What the tests want to know about the rubber blinds. */
#ifndef BLINDS_H
#define BLINDS_H

#define BLINDS_HEIGHT 120 /* height of the object, 15 rows of 8x8 cells */

/* The screen line of each line of the object, from top to bottom. */
void blinds_lines(int at[BLINDS_HEIGHT]);

#endif
