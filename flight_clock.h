#pragma once

// The guest produces a complete display list for every simulation tick.
// A missed presentation drops only the host draw. Keep one absolute timeline
// so a slow swap cannot push all subsequent simulation ticks back.
typedef struct {
 double deadline;
 unsigned skipped;
 int active;
} FlightClock;

enum { FLIGHT_HZ=60, FLIGHT_MAX_SKIPS=3 };
static const double flight_step=1.0/FLIGHT_HZ;

// Pause and photo screens can run inside the flight state. Short lists can
// be incremental updates, including the first frame of a framebuffer fade.
static int flight_can_pace(int state,unsigned words,unsigned time_bits,int hold){
 return state==5 && !hold && words>=160 &&
        time_bits!=0x358637bdu && time_bits!=0x3727c5acu;
}

// Called after the original game update and before the renderer. Prime on
// the first completed swap, excluding the cost of loading a new scene.
static int flight_skip(FlightClock *c,double t){
 if(!c->active)return 0;
 // A discontinuity (e.g. a debugger stop) must not replay stale input in
 // a long burst. For short overruns always submit at least every fourth list.
 if(t>c->deadline+5*flight_step || t<c->deadline-2*flight_step){
  *c=(FlightClock){0};
  return 0;
 }
 if(t<c->deadline || c->skipped>=FLIGHT_MAX_SKIPS){
  c->skipped=0;
  return 0;
 }
 c->skipped++;
 return 1;
}

// Return the delay until the next update. Leave a little slack for vsync
// jitter, but never run a queue of ticks ahead of real time.
static double flight_advance(FlightClock *c,double t){
 if(!c->active){
  c->active=1;
  c->deadline=t+flight_step;
  return 0;
 }
 double wait=c->deadline-t-.001;
 c->deadline+=flight_step;
 return wait>0?wait:0;
}
