/* Large flashes more than three times a second can trigger seizures. This looks at the
** finished pictures, so it covers all effects together. */
#ifndef FLASHGUARD_H
#define FLASHGUARD_H

#include "fb.h"

void flashguard_reset(void);

/* The user can turn it off: then every picture may be shown. A reset does not change that. */
void flashguard_enable(int on);

/* Returns 1 if the picture may be shown. 0: it would flash too often, so keep showing
** the last one. now is in seconds. */
int flashguard_allows(const Framebuffer *fb, double now);

#endif
