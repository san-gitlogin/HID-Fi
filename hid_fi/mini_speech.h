// The offline recogniser (Espressif's MultiNet 7, English, in the Arduino core): whole sentences out of a list, no computer,
// no internet. In a file of its own like mini_net: its headers stay out of the sketch.
// The model (2.75 MB) lies in the "spare" partition behind the home's book. Without it this board simply cannot do it.
#pragma once
#include <stddef.h>
#include <stdint.h>
bool speech_crashed();                                   // the last restart was a crash, and it happened in here
bool speech_begin(const char* partition);                // where the packed model is. false: no memory
extern volatile int speech_step;                         // how far the beginning came
extern volatile int speech_trouble[4];                  // of the last list: no sound found, not taken, refused by the model; ms it took
int  speech_list(const char* const* s, int n);           // the sentences from now on; how many it can say. Slow (seconds)
// The library prints whenever it likes ("Build fst from commands."), onto the same cable as the answers and into the middle of one:
// the answer was broken every time a name had changed (2026-12-29). For the task that calls this, printing goes nowhere.
// quiet false: before the task ends. The system closes what a task prints to in the idle task, whose stack is far too small for that:
// "Stack canary watchpoint triggered (IDLE0)" whenever a board left its home (2026-12-29).
void speech_quiet(bool quiet);
extern volatile float speech_threshold;                  // how sure it has to be, 0 to 1; taken over with the next sentence. 0: the model's own
int  speech_chunk();                                     // samples it wants at a time, 16 kHz
bool speech_sounds(const char* s, char* out, size_t n);  // how it thinks this is spoken (for tests)
void speech_clean();                                     // a new sentence begins
int  speech_hear(const int16_t* pcm, float* sure);       // >= 0 this sentence; -1 go on; -2 it has given up
