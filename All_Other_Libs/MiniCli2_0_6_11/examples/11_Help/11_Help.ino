#include <MiniCli2.h>

MiniCli cli;
MiniCliSchema console(cli);

uint16_t minUs = 1000;
uint16_t maxUs = 2000;

void setup() {
  Serial.begin(115200);

  auto servo = console.object("SERVO");
  servo.topic("Servo principal");
  servo.bind("MIN", &minUs).range(900, 1500).unit("us").help("Position minimale");
  servo.bind("MAX", &maxUs).range(1500, 2100).unit("us").help("Position maximale");

  console.helpCommand();
  console.response("READY");
  console.apply();
  cli.begin(Serial, Serial);

  Serial.println("Try: HELP | HELP SERVO | HELP SERVO MIN");
}

void loop() { cli.tick(); }
