#include "../src/physics.h"
static World W; static CarState CS[NUM_CARS];
int main(void){
  world_build(&W); for(int i=0;i<NUM_CARS;i++) carstate_default(&CS[i],i);
  int ci=3; Car c; car_init(&c,ci,&CS[ci],0,0,0);
  World big=W; big.nObb=0;big.nCirc=0;big.minX=-9999;big.maxX=9999;big.minZ=-9999;big.maxZ=9999;
  c.vf=20;c.gear=3;c.rpm=4000;
  CarInput in={0,1,0,0,0,0,0,1,0,1.0f};
  for(float t=0;t<6;t+=1.f/60.f){
    in.handbrake=0;in.throttle=1;
    if(t<1.0f) in.steer=0; else if(t<1.4f){in.steer=1;in.handbrake=(t>1.15f&&t<1.35f);} else { float b=c.slip; float dcmd=b+0.8f*(b-0.5f); float lk=lerpf(lerpf(1,0.3f,clampf(c.speed/34,0,1)),1.25f,smooth01((fabsf(b)-0.1f)/0.4f)); in.steer=clampf(-dcmd/(c.p.steerMax*lk),-1,1); in.throttle=0.85f;}
    car_update(&c,&in,&big,1.f/60.f);
    static int k=0; if((k++%12)==0) printf("t=%.2f slip=%5.1f steer=%5.2f thr=%.2f hb=%.0f spd=%5.1f yaw=%5.2f rpm=%4.0f gear=%d spinV=%4.1f vl=%5.1f skidR=%.2f\n",t,c.slip*57.3f,in.steer,in.throttle,in.handbrake,c.speed,c.w,c.rpm,c.gear,c.spinV,c.vl,c.skidR);
  }
}
