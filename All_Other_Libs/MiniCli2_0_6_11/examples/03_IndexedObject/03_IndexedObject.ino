#include <MiniCli2.h>

MiniCli cli;
MiniCliSchema console(cli);

struct ServoCfg {
  uint16_t minUs = 1000;
  uint16_t maxUs = 2000;
  bool invert = false;
};

ServoCfg servos[4];

void setup() {
  Serial.begin(115200);

  auto servo = console.indexedObject("SERVO", 1, 4);
  servo.bind("MIN", servos, &ServoCfg::minUs).unit("us");
  servo.bind("MAX", servos, &ServoCfg::maxUs).unit("us");
  servo.bind("INV", servos, &ServoCfg::invert);

  console.helpCommand();
  console.response("READY");
  console.apply();
  cli.begin(Serial, Serial);

  Serial.println("Try: SERVO2 MIN=1100 | SERVO2 INV=1 | SERVO2?");
}

void loop() { cli.tick(); }
