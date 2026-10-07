/* The damage tally: what each player took this match. */
#ifndef MULTI_FILE_TALLY_H
#define MULTI_FILE_TALLY_H

void tally_reset(void);
void tally_add(int slot, float amount);
void tally_log(void);

#endif
