/* The headless host: a virtual clock, scripted keys, screenshots.
 *
 * Time only passes when the game asks for it (waits, ticks, buffer swaps), so a run is the same
 * each time and on both targets.
 * HOST_FRAMES=n          exit after n buffer swaps
 * HOST_KEYS="100:return 160:down"   holds a key (SDL scancode name, spaces as _) from that swap
 *                        for 4 swaps; "200-900:up" holds it over the range
 * HOST_SHOT="90 500"     save what is in the linear frame buffer at these swaps, shot<n>.ppm
 * HOST_VERBOSE=1         one line every 100 swaps, and the files not found
 */
#ifndef HOST_H
#define HOST_H

void host_frame(const void *lfb, int width, int height, int depth);
void host_advance(unsigned ms);
void host_report(unsigned frame);
unsigned host_ms(void);
const unsigned char *host_keys(void);

#endif
