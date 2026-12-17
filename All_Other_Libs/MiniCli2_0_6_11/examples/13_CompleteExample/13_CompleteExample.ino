#include <MiniCli2.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>

// Banc d'essai autonome de la console Mini L&S.
// Aucune sortie, servo, NVS, ESP-NOW ou entree radio n'est utilisee.
// Une commande par ligne. Les commandes valides se terminent par READY.

MiniCli cli;
MiniCliSchema console(cli);

static constexpr uint8_t SERVO_COUNT = 4;
static constexpr uint8_t TRIG_PER_SERVO = 4;
static constexpr uint8_t TRIG_COUNT = SERVO_COUNT * TRIG_PER_SERVO;
static constexpr uint8_t SX_COUNT = 16;
static constexpr uint8_t SXSEQ_COUNT = 4;
static constexpr uint8_t SSEQ_COUNT = 2; // Mini L&S 1.2.2

// -----------------------------------------------------------------------------
// Donnees simulees
// -----------------------------------------------------------------------------

struct SystemCfg { uint8_t mode=0; uint8_t channel=1; uint8_t proto=0; } systemCfg;
struct IrCfg {
  uint8_t servo=1,slow=0,home=0,downWin=0;
  uint16_t upFast=2000,upSlow=1700,maxSlots=0,downSlow=1300;
} irCfg;

struct ServoCfg {
  MiniCliText<60> source;
  uint16_t minUs=1000,maxUs=2000,initUs=1500,speed=180;
  bool invert=false;
  int16_t trim=0;
  uint16_t deadband=0;
  uint8_t limMin=0,limMax=0;
  bool gate=false;
  RculSource gateSource;
  bool gateInvert=false;
  uint8_t gateMode=0;
  uint16_t gateFail=1500,gateUs=1500;
  uint8_t failsafeMode=0;
  uint16_t failsafeUs=1500;
  bool continuous=false;
  uint16_t contNeutral=1500,contDelta=300;
  MiniCliText<60> contDirection,contStop;
  bool contDirInvert=false,contStopInvert=false;
  uint16_t calStep=5;
  int16_t calAdd=0;
  uint8_t calibration=0;
  uint16_t homeUs=1500;
} servos[SERVO_COUNT];

struct MsgCfg { uint8_t channel=1; bool on=false; uint8_t sw=0; bool angle=false,prop=false; } messages[6];

struct SxPinCfg {
  MiniCliText<48> map;
  bool invert=false;
  uint8_t mode=0,effect=0;
  uint32_t fxOn=200,fxOff=200,fxPause=500;
  uint16_t fxPulses=3,fxDelay=100;
  uint8_t fxInc=10,fxInterval=20;
  bool fxInvert=false,level=false;
} sxPins[SX_COUNT];
bool sxEnabled=true;

struct HomeCfg { bool enabled=false,invert=false,instant=false; RculSource source; } homeCfg;
struct OtaCfg { bool enabled=false,invert=false; uint16_t waitMs=1000; RculSource source; } otaCfg;
struct TriggerCfg { bool enabled=false; uint16_t threshold=1500,hysteresis=20; } triggers[TRIG_COUNT];

struct SxSequenceCfg {
  bool enabled=false;
  RculSource source;
  uint16_t interval=500;
  uint8_t loop=0,off=0;
  FixedList<uint8_t,16> pins;
} sxSequences[SXSEQ_COUNT];

struct SequenceCfg { bool automatic=false; uint8_t edge=0; RculSource source; uint16_t steps=0; } sequences[SSEQ_COUNT];

PairNotation sourceNotation("M",1,6,"C",1,16,":");
RculSourceCodec sourceCodec(sourceNotation,"NONE");
PairNotation triggerNotation("S",1,4,"T",1,4,":");
PairSelectorCodec triggerSelector(triggerNotation);
IndexSelectorCodec pinItemSelector("P",1,16);
IndexSelectorCodec sxPinSelector("P",1,16);
SelectorListCodec<16> pinListCodec(pinItemSelector);

const MiniCliSchema::Choice systemModes[]={{"UART",0},{"ESPNOW",1},{"PWM",2}};
const MiniCliSchema::Choice protocols[]={{"SBUS",0},{"SRXL",1},{"SUMD",2},{"IBUS",3},{"JETI",4}};
const MiniCliSchema::Choice gateModes[]={{"LAST",0},{"HOLD",1},{"MIN",2},{"MAX",3},{"CENTER",4},{"FAIL",5}};
const MiniCliSchema::Choice failsafeModes[]={{"OFF",0},{"LAST",1},{"HOLD",2},{"MIN",3},{"MAX",4},{"CENTER",5}};
const MiniCliSchema::Choice swCounts[]={{"0",0},{"4",4},{"8",8},{"16",16}};
const MiniCliSchema::Choice sxModes[]={{"FOLLOW",0},{"TOGGLE",1}};
const MiniCliSchema::Choice sxEffects[]={{"STATIC",0},{"BLINK",1},{"FLASH",2},{"NEON",3},{"HALOGENE",4}};
const MiniCliSchema::Choice loopModes[]={{"WRAP",0},{"HOLD",1},{"PINGPONG",2}};
const MiniCliSchema::Choice offModes[]={{"NONE",0},{"BOTTOM",1},{"TOP",2},{"BOTH",3}};
const MiniCliSchema::Choice edges[]={{"RISE",0},{"FALL",1},{"BOTH",2},{"UP",0},{"DOWN",1},{"ANY",2}};
const MiniCliSchema::Choice calibrationModes[]={{"OFF",0},{"ON",1}};

static int8_t activeCalibration=-1;
static bool debugEnabled=false;

// -----------------------------------------------------------------------------
// Petits outils
// -----------------------------------------------------------------------------

static void copyView(MiniCli::StrView src,char* dst,size_t cap){
  if(!dst||!cap)return;
  size_t n=src.n<cap-1?src.n:cap-1;
  for(size_t i=0;i<n;++i)dst[i]=src.p[i];
  dst[n]=0;
}

static void printSource(const RculSource& source,Stream& out){ sourceCodec.print(&source,out); }

// -----------------------------------------------------------------------------
// Commandes globales simulees
// -----------------------------------------------------------------------------

static bool cmdSave(Stream& out){ out.println("SIM SAVE: configuration memorisee en RAM seulement"); return true; }
static bool cmdLoad(Stream& out){ out.println("SIM LOAD: aucune NVS utilisee"); return true; }
static bool cmdDefaults(Stream& out){ out.println("SIM DEFAULTS: demonstration sans reinitialisation globale"); return true; }
static bool cmdReboot(Stream& out){ out.println("SIM REBOOT: redemarrage volontairement bloque"); return true; }
static bool cmdDebug(Stream& out){ debugEnabled=!debugEnabled;out.print("SIM DBG=");out.println(debugEnabled?"ON":"OFF");return true; }
static bool cmdMac(Stream& out){ out.println("MAC=02:00:00:00:00:01 (simulation)"); return true; }
static bool cmdCalPlus(Stream& out){
  if(activeCalibration<0){out.println("ERR CAL: no active servo");return false;}
  servos[activeCalibration].calAdd+=(int16_t)servos[activeCalibration].calStep;
  out.print("SIM CAL+ SERVO");out.print(activeCalibration+1);out.print(" OFFSET=");out.println(servos[activeCalibration].calAdd);return true;
}
static bool cmdCalMinus(Stream& out){
  if(activeCalibration<0){out.println("ERR CAL: no active servo");return false;}
  servos[activeCalibration].calAdd-=(int16_t)servos[activeCalibration].calStep;
  out.print("SIM CAL- SERVO");out.print(activeCalibration+1);out.print(" OFFSET=");out.println(servos[activeCalibration].calAdd);return true;
}

// -----------------------------------------------------------------------------
// Callbacks particuliers
// -----------------------------------------------------------------------------

static bool resetIr(MiniCli::Ctx& ctx,MiniCli::StrView,bool& changed){
  changed=true;ctx.out.println("SIM IR slots=0");return true;
}

static bool setServoCal(MiniCli::Ctx& ctx,MiniCli::StrView value,bool& changed){
  char tmp[12];copyView(value,tmp,sizeof(tmp));
  if(!strcasecmp(tmp,"ON")||!strcmp(tmp,"1")){servos[ctx.objIdx0].calibration=1;activeCalibration=(int8_t)ctx.objIdx0;changed=true;ctx.out.println("SIM CAL=ON");return true;}
  if(!strcasecmp(tmp,"OFF")||!strcmp(tmp,"0")){servos[ctx.objIdx0].calibration=0;if(activeCalibration==(int8_t)ctx.objIdx0)activeCalibration=-1;changed=true;ctx.out.println("SIM CAL=OFF");return true;}
  if(!strcmp(tmp,"?")){ctx.out.print("CAL=");ctx.out.println(servos[ctx.objIdx0].calibration?"ON":"OFF");changed=false;return true;}
  ctx.out.println("ERR CAL=ON|OFF|?");return false;
}

static bool sequenceAction(MiniCli::Ctx& ctx,MiniCli::StrView args,bool& changed){
  changed=!strcmp(ctx.fieldName?ctx.fieldName:"","ADD")||!strcmp(ctx.fieldName?ctx.fieldName:"","CLEAR");
  ctx.out.print("SIM SSEQ");ctx.out.print(ctx.objIdx0+1);ctx.out.print(' ');ctx.out.print(ctx.fieldName?ctx.fieldName:"ACTION");
  if(!args.empty()){ctx.out.print(" ARGS=");for(uint16_t i=0;i<args.n;++i)ctx.out.print(args.p[i]);}
  if(ctx.fieldName&&!strcmp(ctx.fieldName,"ADD"))sequences[ctx.objIdx0].steps++;
  if(ctx.fieldName&&!strcmp(ctx.fieldName,"CLEAR"))sequences[ctx.objIdx0].steps=0;
  ctx.out.println();return true;
}

static bool sxSequenceReset(MiniCli::Ctx& ctx,MiniCli::StrView,bool& changed){changed=true;ctx.out.print("SIM SXSEQ");ctx.out.print(ctx.objIdx0+1);ctx.out.println(" RESET");return true;}

// Action native MiniCli2 v0.6 : pas de valeur artificielle pour TOGGLE.
static bool sxToggleAction(MiniCli::Ctx& ctx,uint8_t pin0,bool& changed){
  if(pin0>=SX_COUNT){ctx.out.println("ERR SX PIN");return false;}
  sxPins[pin0].level=!sxPins[pin0].level;
  changed=false;
  ctx.out.print("SIM SX P");ctx.out.print(pin0+1);ctx.out.println(" TOGGLE");
  return true;
}
// -----------------------------------------------------------------------------
// Queries
// -----------------------------------------------------------------------------
// Aucun formatter manuel : MiniCli2 genere les OBJ? depuis les bindings.

// -----------------------------------------------------------------------------
// Declaration MiniCli2
// -----------------------------------------------------------------------------

void setup(){
  Serial.begin(115200);delay(2000);
  for(uint8_t i=0;i<SERVO_COUNT;++i){strcpy(servos[i].source.value,"NONE");strcpy(servos[i].contDirection.value,"NONE");strcpy(servos[i].contStop.value,"NONE");}
  for(uint8_t i=0;i<SX_COUNT;++i)strcpy(sxPins[i].map.value,"NONE");

  console.command("SAVE",cmdSave).command("LOAD",cmdLoad).command("DEFAULTS",cmdDefaults)
         .command("REBOOT",cmdReboot).command("DBG",cmdDebug).command("MAC",cmdMac)
         .command("CAL+",cmdCalPlus).command("CAL-",cmdCalMinus);

  auto sys=console.object("SYS");
  sys.topic("Mode d'entree et protocole");
  sys.bindEnum("MODE",&systemCfg.mode,systemModes,3).help("UART, ESPNOW ou PWM");
  sys.bind("CH",&systemCfg.channel).range(1,14).help("Canal ESP-NOW");
  sys.bindEnum("PROTO",&systemCfg.proto,protocols,5).help("Protocole radio UART");

  auto ir=console.object("IR");
  ir.topic("Reglages du treuil IR");
  ir.bind("SERVO",&irCfg.servo).range(1,4).help("Numero du servo");
  ir.bind("SLOW",&irCfg.slow).range(0,50);
  ir.bind("UPFAST",&irCfg.upFast).range(1500,2100).unit("us");
  ir.bind("UPSLOW",&irCfg.upSlow).range(1500,2100).unit("us");
  ir.bind("HOME",&irCfg.home).range(0,2);
  ir.action("RESET",resetIr).describe("RESET","Remet le compteur de slots a zero");
  ir.bind("MAX",&irCfg.maxSlots).range(0,20000);
  ir.bind("DOWNWIN",&irCfg.downWin).range(0,50);
  ir.bind("DOWNSLOW",&irCfg.downSlow).range(1000,1495).unit("us");

  auto servo=console.indexedObject("SERVO",1,4);
  servo.topic("Configuration des quatre servos").queryAll();
  servo.bindText("SRC",servos,&ServoCfg::source).help("Mx:Cy, SBUS:n, NONE ou expression");
  servo.bind("MIN",servos,&ServoCfg::minUs).range(900,2000).unit("us");
  servo.bind("MAX",servos,&ServoCfg::maxUs).range(1000,2100).unit("us");
  servo.bind("INIT",servos,&ServoCfg::initUs).range(900,2100).unit("us");
  servo.bind("SPEED",servos,&ServoCfg::speed).range(0,360).unit("deg/s");
  servo.bind("INV",servos,&ServoCfg::invert);
  servo.bind("TRIM",servos,&ServoCfg::trim).range(-500,500).unit("us");
  servo.bind("DEADBAND",servos,&ServoCfg::deadband).range(0,100).unit("us");
  servo.bind("LIMMIN",servos,&ServoCfg::limMin).range(0,2);
  servo.bind("LIMMAX",servos,&ServoCfg::limMax).range(0,2);
  servo.bind("GATE",servos,&ServoCfg::gate);
  servo.bindCustom("GSRC",servos,&ServoCfg::gateSource,sourceCodec).help("Source RCUL ou NONE");
  servo.bind("GINV",servos,&ServoCfg::gateInvert);
  servo.bindEnum("GMODE",servos,&ServoCfg::gateMode,gateModes,6);
  servo.bind("GFAIL",servos,&ServoCfg::gateFail).range(900,2100).unit("us");
  servo.bind("GUS",servos,&ServoCfg::gateUs).range(900,2100).unit("us");
  servo.bindEnum("FSMODE",servos,&ServoCfg::failsafeMode,failsafeModes,6);
  servo.bind("FSUS",servos,&ServoCfg::failsafeUs).range(900,2100).unit("us");
  servo.bind("CONTON",servos,&ServoCfg::continuous);
  servo.bind("CONTNEUTRAL",servos,&ServoCfg::contNeutral).range(500,2500).unit("us");
  servo.bind("CONTDELTA",servos,&ServoCfg::contDelta).range(0,1000).unit("us");
  servo.bindText("CONTDIR",servos,&ServoCfg::contDirection);
  servo.bindText("CONTSTOP",servos,&ServoCfg::contStop);
  servo.bind("CONTDIRINV",servos,&ServoCfg::contDirInvert);
  servo.bind("CONTSTOPINV",servos,&ServoCfg::contStopInvert);
  servo.bind("CALSTEP",servos,&ServoCfg::calStep).range(1,100).unit("us");
  servo.bind("CALADD",servos,&ServoCfg::calAdd).range(-500,500).unit("us");
  servo.param("CAL",setServoCal).describe("CAL","Calibration ON, OFF ou ?");
  servo.bind("HOMEUS",servos,&ServoCfg::homeUs).range(900,2100).unit("us");

  auto msg=console.indexedObject("M",1,6);
  msg.topic("Configuration des messages RCUL").multiple(8).queryAll();
  msg.bind("CH",messages,&MsgCfg::channel).range(1,50);
  msg.bind("ON",messages,&MsgCfg::on);
  msg.bindEnum("SW",messages,&MsgCfg::sw,swCounts,4);
  msg.bind("A",messages,&MsgCfg::angle);
  msg.bind("P",messages,&MsgCfg::prop);

  auto sx=console.object("SX");
  sx.topic("Sorties SX avec selecteur P1 a P16").selector(sxPinSelector).queryAll(16);
  sx.bind("ENABLE",&sxEnabled);
  sx.bindSelectedText("MAP",sxPins,&SxPinCfg::map);
  sx.bindSelected("INV",sxPins,&SxPinCfg::invert);
  sx.bindSelectedEnum("MODE",sxPins,&SxPinCfg::mode,sxModes,2);
  sx.bindSelectedEnum("FX",sxPins,&SxPinCfg::effect,sxEffects,5);
  sx.bindSelected("WRITE",sxPins,&SxPinCfg::level);
  sx.actionSelected("TOGGLE",sxToggleAction);
  sx.bindSelected("FXON",sxPins,&SxPinCfg::fxOn).unit("ms");
  sx.bindSelected("FXOFF",sxPins,&SxPinCfg::fxOff).unit("ms");
  sx.bindSelected("FXPAUSE",sxPins,&SxPinCfg::fxPause).unit("ms");
  sx.bindSelected("FXPULSES",sxPins,&SxPinCfg::fxPulses);
  sx.bindSelected("FXDELAY",sxPins,&SxPinCfg::fxDelay).unit("ms");
  sx.bindSelected("FXINC",sxPins,&SxPinCfg::fxInc);
  sx.bindSelected("FXINTERVAL",sxPins,&SxPinCfg::fxInterval);
  sx.bindSelected("FXINV",sxPins,&SxPinCfg::fxInvert);
  sx.describe("MAP","Source de commande de la sortie").usage("MAP","MAP=M<1..6>:C<1..16>|TRIG<1..4>:S<1..4>|NONE").example("MAP","SX P3 MAP=M1:C2");
  sx.describe("INV","Inverse la sortie").usage("INV","INV=0|1").example("INV","SX P3 INV=1");
  sx.describe("MODE","Mode de suivi de la sortie").usage("MODE","MODE=FOLLOW|TOGGLE").example("MODE","SX P3 MODE=TOGGLE");
  sx.describe("FX","Effet lumineux applique a la sortie").usage("FX","FX=STATIC|BLINK|FLASH|NEON|HALOGENE").example("FX","SX P3 FX=BLINK");
  sx.describe("WRITE","Force immediatement le niveau logique").usage("WRITE","WRITE=0|1").example("WRITE","SX P3 WRITE=1");
  sx.describe("TOGGLE","Inverse immediatement le niveau logique").example("TOGGLE","SX P3 TOGGLE");
  sx.describe("FXON","Duree allumee de BLINK").usage("FXON","FXON=<ms>").example("FXON","SX P3 FXON=200");
  sx.describe("FXOFF","Duree eteinte de BLINK").usage("FXOFF","FXOFF=<ms>").example("FXOFF","SX P3 FXOFF=300");
  sx.describe("FXPAUSE","Pause entre groupes d'impulsions").usage("FXPAUSE","FXPAUSE=<ms>").example("FXPAUSE","SX P3 FXPAUSE=500");
  sx.describe("FXPULSES","Nombre d'impulsions par groupe").usage("FXPULSES","FXPULSES=<0..65535>").example("FXPULSES","SX P3 FXPULSES=4");
  sx.describe("FXDELAY","Delai initial de l'effet").usage("FXDELAY","FXDELAY=<ms>").example("FXDELAY","SX P3 FXDELAY=100");
  sx.describe("FXINC","Increment de variation de luminosite").usage("FXINC","FXINC=<0..255>").example("FXINC","SX P3 FXINC=10");
  sx.describe("FXINTERVAL","Intervalle de variation de luminosite").usage("FXINTERVAL","FXINTERVAL=<0..255>").example("FXINTERVAL","SX P3 FXINTERVAL=20");
  sx.describe("FXINV","Inverse le fonctionnement interne de l'effet").usage("FXINV","FXINV=0|1").example("FXINV","SX P3 FXINV=1");

  auto ota=console.object("OTA");
  ota.topic("Declenchement OTA au demarrage");
  ota.bind("ENABLE",&otaCfg.enabled);ota.bindCustom("SRC",&otaCfg.source,sourceCodec);ota.bind("INV",&otaCfg.invert);ota.bind("WAIT",&otaCfg.waitMs).range(100,10000).unit("ms");

  auto home=console.object("HOMECTRL");
  home.topic("Commande de retour HOME");
  home.bind("ENABLE",&homeCfg.enabled);home.bind("INV",&homeCfg.invert);home.bind("INSTANT",&homeCfg.instant);home.bindCustom("SRC",&homeCfg.source,sourceCodec);

  auto trig=console.indexedObject("TRIG",1,16);
  trig.topic("Declencheurs S1:T1 a S4:T4").selector(triggerSelector).queryAll();
  trig.bind("ENABLE",triggers,&TriggerCfg::enabled);
  trig.bind("THR",triggers,&TriggerCfg::threshold).range(500,2500).unit("us");
  trig.bind("HYST",triggers,&TriggerCfg::hysteresis).range(0,500).unit("us");

  auto sxseq=console.indexedObject("SXSEQ",1,4);
  sxseq.topic("Sequences des sorties SX").queryAll();
  sxseq.bind("ENABLE",sxSequences,&SxSequenceCfg::enabled);
  sxseq.bindCustom("SRC",sxSequences,&SxSequenceCfg::source,sourceCodec);
  sxseq.bind("INT",sxSequences,&SxSequenceCfg::interval).range(10,60000).unit("ms");
  sxseq.bindEnum("LOOP",sxSequences,&SxSequenceCfg::loop,loopModes,3);
  sxseq.bindEnum("OFF",sxSequences,&SxSequenceCfg::off,offModes,4);
  sxseq.bindCustom("PINS",sxSequences,&SxSequenceCfg::pins,pinListCodec);
  sxseq.action("RESET",sxSequenceReset);

  auto sseq=console.indexedObject("SSEQ",1,SSEQ_COUNT);
  sseq.topic("Sequences generales").queryAll();
  sseq.bind("AUTO",sequences,&SequenceCfg::automatic);
  sseq.bindEnum("EDGE",sequences,&SequenceCfg::edge,edges,6);
  sseq.bindCustom("SRC",sequences,&SequenceCfg::source,sourceCodec);
  sseq.rawAction("ADD",sequenceAction).action("RUN",sequenceAction).action("STOP",sequenceAction).action("RESET",sequenceAction).action("CLEAR",sequenceAction);
  sseq.describe("ADD","Ajoute une etape simulee").usage("ADD","ADD <arguments libres>").example("ADD","SSEQ1 ADD WAIT MS 1000");

  console.helpCommand();
  console.response("READY");
  if(!console.apply())Serial.println("ERR CONSOLE_SCHEMA");
  cli.begin(Serial,Serial);
  Serial.println("MINI L&S CONSOLE DECLARATIVE TEST v0.4.3 READY");
  Serial.println("Envoyer HELP puis une seule commande par ligne");
  Serial.println("Tests: SERVO? | SX? | TRIG? | SXSEQ? | SSEQ?");
  Serial.println("Syntaxe SX: SX P3 FX=NEON | SX P3 TOGGLE | SX P3?");
}

void loop(){ cli.tick(); }
