#ifndef D3_STATDUMP_H
#define D3_STATDUMP_H

// -statdump <file>: when demo playback ends or the game quits, write the game state as text, so a test can compare it
// with a known-good run. Any change in game logic, random number use or fixed-point math changes
// the output; that is what the demo regression test (make test) detects.
void D3_StatDump(void);

#endif
