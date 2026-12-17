#include <MiniCli2.h>

MiniCli cli;
MiniCliSchema console(cli);

uint16_t pulse = 1500;
int16_t trim = 0;
bool invert = false;

void setup() {
  Serial.begin(115200);

  auto servo = console.object("SERVO");
  servo.bind("PULSE", &pulse).range(1000, 2000).unit("us");
  servo.bind("TRIM", &trim).range(-500, 500).unit("us");
  servo.bind("INV", &invert);

  console.helpCommand();
  console.response("READY");
  console.apply();
  cli.begin(Serial, Serial);

  Serial.println("Try: SERVO PULSE=1600 | SERVO TRIM=-20 | SERVO?");
}

void loop() { cli.tick(); }
