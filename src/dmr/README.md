Copied unchanged from OpenDMR (va3bpf/OpenDMR 6923cbc0) and its vocoder (acc30fb), under the licences in their
headers: dmr_l2, crc, ambe*. Change them there, then copy again.

This project's own: front (48 kHz to 9.6 kHz, echo canceller), dmr_rx (sync, timing, equalizer: soft bits), dmr_call
(timeslots, LC, voice frames), fm_rx (FM voice, squelch). dmr_coef.h is made by tools/dmr/train.py.
Nothing here touches the hardware: tools/dmrtest.py runs the same files on the PC.
