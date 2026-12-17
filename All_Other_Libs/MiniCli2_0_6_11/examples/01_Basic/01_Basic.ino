#include <MiniCli2.h>

MiniCli cli;
MiniCliSchema console(cli);

uint8_t speed = 50;
bool enabled = true;

void setup() {
  Serial.begin(115200);

  auto motor = console.object("MOTOR");
  motor.bind("SPEED", &speed).range(0, 100);
  motor.bind("ENABLE", &enabled);

  console.helpCommand();
  console.response("READY");
  console.apply();
  cli.begin(Serial, Serial);

  Serial.println("Try: MOTOR SPEED=75 | MOTOR ENABLE=0 | MOTOR?");
}

void loop() { cli.tick(); }
