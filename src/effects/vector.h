#ifndef VECTOR_H
#define VECTOR_H

#include "space.h"

#define VECTOR_EDGES 12
#define VECTOR_SHAPES 7

/* For the test: the edges of a shape, and those shown now, before rotation. */
void vector_shape(int shape, Vec3 out[VECTOR_EDGES][2]);
void vector_edges(Vec3 out[VECTOR_EDGES][2]);

#endif
