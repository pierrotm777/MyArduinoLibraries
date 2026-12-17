#include <MiniCli2.h>

MiniCli cli;
MiniCliSchema console(cli);

struct ChannelCfg { uint16_t value = 1500; };
ChannelCfg channels[4];

void setup() {
  Serial.begin(115200);

  auto channel = console.indexedObject("CH", 1, 4);
  channel.queryAll();
  channel.bind("VALUE", channels, &ChannelCfg::value).range(1000, 2000).unit("us");

  console.helpCommand();
  console.response("READY");
  console.apply();
  cli.begin(Serial, Serial);

  Serial.println("Try: CH2 VALUE=1700 | CH2? | CH?");
}

void loop() { cli.tick(); }
