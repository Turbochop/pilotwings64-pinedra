#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "flight_clock.h"

// Model wall time used by game logic and by a blocking renderer. Count
// simulated ticks independently of presentations, including clock recovery.
static void replay(double slow){
 FlightClock c={0};
 double t=1000,base=0,peak=0;
 int shown=0,burst=0,max_burst=0,dropped=0;
 for(int tick=0;tick<=900;tick++){
  t+=.005;
  if(flight_skip(&c,t)){
   dropped++;
   if(++burst>max_burst)max_burst=burst;
  }else{
   shown++;burst=0;
   t+=(tick>=300&&tick<600?slow:flight_step)-.005;
  }
  t+=flight_advance(&c,t);
  if(tick==0)base=t;
  double error=t-base-tick*flight_step;
  peak=fmax(peak,fabs(error));
  // A synchronous display may recover at a different phase within a tick.
  if(tick>=610)assert(fabs(error)<flight_step);
 }
 assert(shown+dropped==901&&max_burst<=3);
 assert(slow>flight_step?dropped>0:dropped==0);
 assert(peak<.044);
 printf("Render interval %.2f ms, %d shown, %d omitted, max drift %.2f ms\n",
        slow*1000,shown,dropped,peak*1000);
}

int main(void){
 assert(flight_can_pace(5,160,0x3c888889u,0));
 assert(flight_can_pace(5,300,0,0));
 for(int i=0;i<=15;i++)if(i!=5)assert(!flight_can_pace(i,500,0x3c888889u,0));
 assert(!flight_can_pace(5,200,0x358637bdu,0)); // pause
 assert(!flight_can_pace(5,200,0x3727c5acu,0)); // album
 assert(!flight_can_pace(5,200,0x3c888889u,1)); // black hold
 assert(!flight_can_pace(5,26,0x3c888889u,0));  // fade quad
 FlightClock c={0};
 assert(!flight_skip(&c,0)&&flight_advance(&c,.2)==0);
 assert(!flight_skip(&c,2)&&!c.active); // long stall
 assert(flight_advance(&c,2.03)==0);
 assert(!flight_skip(&c,2.035));
 assert(flight_advance(&c,2.036)>.009); // early return
 assert(!flight_skip(&c,1)&&!c.active); // clock changed
 replay(flight_step);
 replay(.020);
 replay(.026);
 replay(.038);
 replay(.042);
 puts("Flight clock passed");
 return 0;
}
