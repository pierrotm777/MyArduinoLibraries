#include <MiniCli2.h>

MiniCli cli;
MiniCliSchema console(cli);

bool enabled = false;

bool startMotor(MiniCli::Ctx& ctx, MiniCli::StrView, bool& changed) {
  enabled = true;
  changed = true;
  ctx.out.println("Motor started");
  return true;
}

void setup() {
  Serial.begin(115200);

  auto motor = console.object("MOTOR");
  motor.bind("ENABLE", &enabled);
  motor.action("START", startMotor);

  console.helpCommand();
  console.response("READY");
  console.apply();
  cli.begin(Serial, Serial);

  Serial.println("Try: MOTOR START | MOTOR?");
}

void loop() { cli.tick(); }
