#include <MiniCli2.h>

MiniCli cli;
MiniCliSchema console(cli);

// -----------------------------------------------------------------------------
// Cet exemple montre les 3 cas les plus courants :
//
// 1) bind()  : MiniCli2 modifie DIRECTEMENT une variable.
// 2) param() : MiniCli2 appelle une FONCTION qui traite la nouvelle valeur.
// 3) action(): MiniCli2 appelle une FONCTION sans valeur a affecter.
//
// Regle pratique :
// - simple valeur de configuration                  -> bind()
// - valeur qui exige aussi un traitement            -> param() / callback
// - ordre immediat (START, STOP, RESET, PLAY, etc.) -> action()
// -----------------------------------------------------------------------------

uint8_t volume = 50;       // configuration simple
uint8_t engine = 0;        // 0=DIESEL, 1=STEAM
bool engineRunning = false;

// Callback de parametre : changer ENGINE doit aussi simuler un rechargement audio.
bool textEquals(MiniCli::StrView value, const char* word) {
  size_t n = strlen(word);
  if (value.n != n) return false;
  for (size_t i = 0; i < n; ++i) {
    char a = value.p[i];
    char b = word[i];
    if (a >= 'a' && a <= 'z') a -= ('a' - 'A');
    if (b >= 'a' && b <= 'z') b -= ('a' - 'A');
    if (a != b) return false;
  }
  return true;
}

bool setEngine(MiniCli::Ctx& ctx, MiniCli::StrView value, bool& changed) {
  uint8_t newEngine;

  if (textEquals(value, "DIESEL")) newEngine = 0;
  else if (textEquals(value, "STEAM")) newEngine = 1;
  else {
    ctx.out.println("ERR ENGINE=DIESEL|STEAM");
    return false;
  }

  engine = newEngine;
  changed = true;

  // Ici, dans un vrai firmware Sound & Smoke, on pourrait par exemple :
  // stopEngineAudio();
  // loadEngineSounds(engine);
  // configureAudioBuffers();
  ctx.out.print("SIM reload audio for ");
  ctx.out.println(engine == 0 ? "DIESEL" : "STEAM");
  return true;
}

// Action : START n'est pas une valeur de configuration.
bool startEngine(MiniCli::Ctx& ctx, MiniCli::StrView, bool& changed) {
  engineRunning = true;
  changed = false;
  ctx.out.println("SIM engine started");
  return true;
}

void setup() {
  Serial.begin(115200);

  auto audio = console.object("AUDIO");
  audio.topic("Difference entre bind, callback et action");

  // Cas 1 : ecriture directe. AUDIO VOLUME=80 fait directement volume = 80.
  audio.bind("VOLUME", &volume)
       .range(0, 100)
       .help("Valeur simple : modification directe par MiniCli2");

  // Cas 2 : callback. MiniCli2 transmet la valeur a setEngine().
  audio.param("ENGINE", setEngine)
       .describe("ENGINE", "Parametre avec traitement metier")
       .usage("ENGINE", "ENGINE=DIESEL|STEAM")
       .example("ENGINE", "AUDIO ENGINE=DIESEL");

  // Cas 3 : action. Aucune valeur n'est affectee directement.
  audio.action("START", startEngine)
       .describe("START", "Execute une action immediate")
       .example("START", "AUDIO START");

  console.helpCommand();
  console.response("READY");
  console.apply();
  cli.begin(Serial, Serial);

  Serial.println("Try:");
  Serial.println("  AUDIO VOLUME=80   -> bind(): volume est modifie directement");
  Serial.println("  AUDIO ENGINE=STEAM -> param(): setEngine() est appelee");
  Serial.println("  AUDIO START        -> action(): startEngine() est appelee");
  Serial.println("  AUDIO?");
  Serial.println("  HELP AUDIO");
}

void loop() { cli.tick(); }
