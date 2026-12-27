/* What the demo and the tests need to know about the fireworks. */
#ifndef FIREWORKS_H
#define FIREWORKS_H

/* Something stands in the middle, so most rockets burst beside it. */
void fireworks_set_crowded(int on);
/* The biggest burst of all, at once and in the middle: behind the dancer. */
void fireworks_salute(void);

/* For the tests: how many pixels the last rocket was away from where it should burst; how many
** bursts there were so far; and how many large ones are in the sky. */
float fireworks_missed(void);
int fireworks_bursts(void);
int fireworks_large(void);

#endif
