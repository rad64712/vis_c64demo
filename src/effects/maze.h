/* For the test of the maze ground. */
#ifndef MAZE_H
#define MAZE_H

#define MAZE_ROWS 32
#define MAZE_COLUMNS 128

/* Each line, by row and column of its cell: 0 or 1 for the diagonal, + 2 while it turns, + 4 if it
** belongs to the second maze. Returns the number of the first row, the nearest one. */
int maze_lines(unsigned char out[MAZE_ROWS][MAZE_COLUMNS]);
/* The rings that are on their way. */
int maze_rings(void);

#endif
