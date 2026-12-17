#include <MiniCli2.h>

MiniCli cli;
MiniCliSchema console(cli);

MiniCliText<32> name;

void setup() {
  Serial.begin(115200);

  auto device = console.object("DEVICE");
  device.bindText("NAME", &name);

  console.helpCommand();
  console.response("READY");
  console.apply();
  cli.begin(Serial, Serial);

  Serial.println("Try: DEVICE NAME=RADAR | DEVICE?");
}

void loop() { cli.tick(); }
