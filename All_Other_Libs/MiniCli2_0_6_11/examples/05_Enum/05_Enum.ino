#include <MiniCli2.h>

MiniCli cli;
MiniCliSchema console(cli);

uint8_t mode = 0;

const MiniCliSchema::Choice modes[] = {
  {"OFF", 0}, {"AUTO", 1}, {"MANUAL", 2}
};

void setup() {
  Serial.begin(115200);

  auto motor = console.object("MOTOR");
  motor.bindEnum("MODE", &mode, modes, 3);

  console.helpCommand();
  console.response("READY");
  console.apply();
  cli.begin(Serial, Serial);

  Serial.println("Try: MOTOR MODE=AUTO | MOTOR? | HELP MOTOR");
}

void loop() { cli.tick(); }
