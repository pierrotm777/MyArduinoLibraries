#include <Arduino.h>
#include <ConfigStore.h>
struct Sys { uint8_t mode=1; uint8_t ch=1; } sys;
struct Servo { uint16_t minUs=1000,maxUs=2000; } servo[4];
ConfigStore store("cfg2_test");
void setup(){
  Serial.begin(115200); delay(1000);
  store.add("SYS",1,&sys,sizeof(sys));
  store.add("SERVO",1,servo,sizeof(servo));
  store.begin();
  Serial.print("BOOT "); Serial.println(ConfigStore::resultText(store.load()));
  store.printStatus(Serial);
}
void loop(){}
