#include <MiniCli2.h>

MiniCli cli;
MiniCliSchema console(cli);

RculSource source;
PairNotation sourceNotation("M", 1, 6, "C", 1, 16, ":");
RculSourceCodec sourceCodec(sourceNotation, "NONE");

void setup() {
  Serial.begin(115200);

  auto motor = console.object("MOTOR");
  motor.bindCustom("SRC", &source, sourceCodec).help("Source RCUL ou NONE");

  console.helpCommand();
  console.response("READY");
  console.apply();
  cli.begin(Serial, Serial);

  Serial.println("Try: MOTOR SRC=M2:C5 | MOTOR? | MOTOR SRC=NONE");
}

void loop() { cli.tick(); }
