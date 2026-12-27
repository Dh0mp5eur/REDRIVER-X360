#ifndef WATCH_H
#define WATCH_H

/* The graphics options as the game has them now, on one line. */
void watch_settings(char *text, int size);

/* Once a drawn frame. 1 when the options are no longer those of the last time. */
int watch_frame(void);

/* What there was to draw since the last call, the means and the most of a frame, on one line. */
void watch_counts(char *text, int size);

const char *watch_city(void);

#endif
