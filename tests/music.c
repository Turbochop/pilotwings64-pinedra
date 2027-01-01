#include <stdatomic.h>
static _Atomic unsigned mission_phase;
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int limit = 1;
static unsigned char rom[1 << 23];
static float clamp(float x, float a, float b) { return fminf(fmaxf(x, a), b); }
static int attempts, steals, peakVoices, looped, panActive, fxActive, progActive, bends, peakRaw;
static int decays, linear, pedalEvents, pedalNotes, pedalReleases, heldSamples[32], longestHold;
static int channel_voices(int c);
#include "audit_mixer.inc"
static int channel_voices(int c) {
  int n = 0;
  for (int j = 0; j < 32; j++)
    if (keys[j].wave && keys[j].chan == c)
      n++;
  return n;
}
int main(int argc, char **argv) {
  if (argc != 4)
    return 2;
  FILE *f = fopen(argv[1], "rb");
  if (!f || fread(rom, 1, sizeof rom, f) != sizeof rom)
    return 3;
  fclose(f);
  int song = atoi(argv[2]), blocks = atoi(argv[3]);
  audio_assets();
  music_start(song);
  seqnotes = 0;
  int16_t out[960];
  double power = 0;
  int max = 0, clips = 0, end = -1, count = 0, quiet = 0, longest = 0;
  for (int i = 0; i < blocks; i++) {
    mix_audio(NULL, (uint8_t *)out, sizeof out);
    int n = 0;
    for (int j = 0; j < 32; j++)
      n += keys[j].wave != NULL;
    if (n > peakVoices)
      peakVoices = n;
    if (!active && end < 0)
      end = i;
    int peak = 0;
    for (int k = 0; k < 960; k++) {
      int a = abs(out[k]);
      if (a > peak)
        peak = a;
      if (a >= 32767)
        clips++;
      power += (double)a * a;
    }
    quiet = peak < 8 ? quiet + 1 : 0;
    if (quiet > longest && active)
      longest = quiet;
    if (peak > max)
      max = peak;
    count++;
    if (!active && !n && i > end + 9)
      break;
  }
  printf("%d %d %d %d %d %d %d %d %d %d %d %d %d %d %.3f %d %d %d %d %d %d %d %d %.2f\n", attempts, seqnotes, steals, peakVoices,
         bends, looped, panActive, fxActive, progActive, active, end, count, max, clips,
         10 * log10(power / count / 960 / 32768 / 32768), longest, peakRaw, decays, linear, pedalEvents, pedalNotes,
         pedalReleases, longestHold, 20*log10(sequence_trim));
  return 0;
}
