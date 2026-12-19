/* Baseband experiment: H-CPM frequency deviation at 8000 samples/s.
 * Output unit is 0.25 Hz. Scaling to a board DAC requires RF calibration.
 * Zero-initialise the state before a new waveform. This routine has no I/O. */
#ifndef HCPM8_H
#define HCPM8_H

#include <stdint.h>

typedef struct {
    int8_t symbols[4];       /* newest first; zero history means no prior pulse */
    unsigned next_quarter;   /* next sample time in quarter-symbol periods */
} hcpm8_state;

static inline unsigned hcpm8_step(hcpm8_state *s, int symbol, int16_t out[2])
{
    /* Four fractional phases of the four-symbol frequency pulse (TIA-102.BBAB 4.1.2). */
    static const int16_t taps[4][4] = {
        {  0,  460, 3068, 460},
        {-24, 1177, 2784,  63},
        {-49, 2054, 2054, -49},
        { 63, 2784, 1177, -24}
    };
    for (unsigned k = 3; k > 0; --k)
        s->symbols[k] = s->symbols[k - 1];
    s->symbols[0] = (int8_t)symbol;
    unsigned n = 0;
    while (s->next_quarter < 4) {
        int32_t deviation = 0;
        for (unsigned k = 0; k < 4; ++k)
            deviation += s->symbols[k] * taps[s->next_quarter][k];
        out[n++] = (int16_t)deviation;
        s->next_quarter += 3;
    }
    s->next_quarter -= 4;
    return n;
}

/* Input is the signed modulation symbol (-3, -1, +1, +3).
 * Returns 1 or 2 samples, or 0 for an invalid input, leaving state intact. */
static inline unsigned hcpm8_push(hcpm8_state *s, int symbol, int16_t out[2])
{
    if (symbol != -3 && symbol != -1 && symbol != 1 && symbol != 3)
        return 0;
    return hcpm8_step(s, symbol, out);
}

/* Advance the pulse shaper through an unmodulated guard symbol. */
static inline unsigned hcpm8_guard(hcpm8_state *s, int16_t out[2])
{
    return hcpm8_step(s, 0, out);
}
#endif
