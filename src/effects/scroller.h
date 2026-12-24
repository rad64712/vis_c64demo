#ifndef SCROLLER_H
#define SCROLLER_H

/* Sets the text of fx_scroller and starts it at the right edge. Only characters of
** the font are shown. Call it before fx_scroller.init or at any later time. */
void scroller_set_text(const char *text);

#endif
