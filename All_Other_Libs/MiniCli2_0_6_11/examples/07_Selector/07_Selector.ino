#include <MiniCli2.h>

MiniCli cli;
MiniCliSchema console(cli);

struct OutputCfg { bool invert = false; };
OutputCfg outputs[4];
IndexSelectorCodec outputSelector("P", 1, 4);

void setup() {
  Serial.begin(115200);

  auto out = console.object("OUT");
  out.selector(outputSelector).queryAll(4);
  out.bindSelected("INV", outputs, &OutputCfg::invert);

  console.helpCommand();
  console.response("READY");
  console.apply();
  cli.begin(Serial, Serial);

  Serial.println("Try: OUT P2 INV=1 | OUT P2? | OUT?");
}

void loop() { cli.tick(); }
