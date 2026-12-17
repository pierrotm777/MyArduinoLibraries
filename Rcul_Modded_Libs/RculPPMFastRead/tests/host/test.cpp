#include <RculPPMFastRead.h>
#include <RculRxSerialFast.h>
#include <assert.h>
#include <stdio.h>
uint32_t clockUs=0;
void (*extCallback)()=nullptr;
uint8_t attachedIRQ=255;
void (*pcCallback)()=nullptr;
bool rising=true,pcEnabled=false;
RculPPMFastRead r;
void edge(uint32_t dt) {
  clockUs+=dt;
  if(extCallback)extCallback();
  else if(pcCallback && pcEnabled)pcCallback();
  else assert(false);
}
void start(uint8_t pin=2) {
  assert(r.attach(pin));
  assert(!r.isSynchro(0));
  edge(100);edge(5000);
}
void frame(uint16_t x=1500, uint8_t n=8) {
  unsigned sum=0;
  for(uint8_t i=1;i<=n;++i) {
    uint16_t v=(i==5)?x:1500;
    edge(v);sum+=v;
  }
  edge((sum<17000)?20000-sum:4000);
}
int main(){
  r.trackChId(5);
  start(); assert(attachedIRQ==1);
  frame(1234);assert(r.detectedChannelNb()==8);assert(r.width_us(5)==1234);assert(r.cppmPeriod_us()==20000);assert(r.isSynchro(0));assert(!r.isSynchro(0));assert(r.isSynchro(7));assert(!r.isSynchro(7));assert(!r.isSynchro(8));assert(r.signalPresent());
  assert(r.width_us(0)==1500);assert(r.width_us(17)==1500);
  edge(1600);edge(1600);edge(1600);edge(1600);edge(1777);assert(r.width_us(5)==1234);edge(5000);assert(r.width_us(5)==1777);
  r.isSynchro(0);edge(1500);edge(100);edge(1500);edge(5000);assert(!r.isSynchro(0));assert(r.width_us(5)==1777);
  frame(1430,17);assert(!r.isSynchro(0));frame(1430);assert(r.isSynchro(0));
  clockUs+=101000;assert(!r.signalPresent());edge(1);assert(!r.detectedChannelNb());edge(5000);frame(1567);assert(r.width_us(5)==1567);assert(r.signalPresent());
  r.detach();assert(!extCallback);assert(!r.signalPresent());
  assert(!r.attach(4));assert(!r.attach(255));
  clockUs=0xFFFFD000UL;start();frame(1488);assert(r.width_us(5)==1488);assert(r.signalPresent());
#if RCUL_PPM_FAST_SINGLE_CHANNEL
  r.trackChId(6);assert(!r.detectedChannelNb());edge(5000);frame();frame();assert(r.width_us(6)==1500);assert(r.RculGetWidth_us(RCUL_NO_CH)==1500);
  r.trackChId(5);
#endif
  start();
  RculRxSerialFast xany(&r, RC_RX_SERIAL_NO_FILTER,5,0);
  char msg[6]={};
  const uint8_t symbols[]={17,1,2,3,4,5,6,2,5,17};
  uint8_t attr=0;
  for(auto s:symbols){frame(1024+56*s);uint8_t a=xany.msgAvailable(msg,sizeof msg);if(a)attr=a;}
  assert(attr==4);assert((uint8_t)msg[0]==0x12 && (uint8_t)msg[1]==0x34 && (uint8_t)msg[2]==0x56 && (uint8_t)msg[3]==0x25);assert(RculRxSerialFast::msgChecksumIsValid(msg,attr));
#if RCUL_PPM_FAST_PCINT
  start(8);assert(pcEnabled && !extCallback);frame(1350);assert(r.width_us(5)==1350);r.detach();assert(!pcEnabled && !pcCallback);
#else
  assert(!r.attach(8));
#endif
  puts("PASS");
}
