#pragma once
#include <stdint.h>
#include <stddef.h>

#ifdef ARDUINO
  #include <Arduino.h>
#else
  class Stream;
  class __FlashStringHelper;
#endif

class MiniCli {
public:
  // ─────────────────────────────────────────────
  // Error system (structured)
  // ─────────────────────────────────────────────
  enum class ErrCode : uint8_t {
    OK = 0,
    UNKNOWN_CMD,
    BAD_OBJECT_INDEX,
    UNKNOWN_SUB,
    BAD_TOKEN,
    EXPECTED_KV,
    VERB_NOT_ALLOWED,
    UNKNOWN_KEY,
    KEY_NOT_INDEXABLE,
    KEY_INDEX_OOR,
    TOO_MANY_KV,
    QMARK_MUST_BE_LAST,
    BAD_SELECTOR,
  };

  struct Err {
    ErrCode code;
    const char* detail;   // optional (pointer to temp token buffer)
  };

  // ─────────────────────────────────────────────
  // Capabilities
  // ─────────────────────────────────────────────
  enum ObjectFlags : uint16_t {
    OBJ_ALLOW_QUERY_INLINE = 1u << 0,  // OBJ? / SUB? / selector?
    OBJ_ALLOW_SUBS         = 1u << 1,  // SUBOBJ
    OBJ_ALLOW_SELECTOR     = 1u << 2,  // object-level selectorParse
    OBJ_ALLOW_BARE_VERB    = 1u << 3,  // allow token without '=' to dispatch a VERB command
    OBJ_ALLOW_MULTI_KV     = 1u << 4,  // allow multiple KV in one command (still bounded by maxKvPerCmd)
    OBJ_QUERY_AFTER_EXEC   = 1u << 5,  // call onQuery after exec (legacy behavior)
  };

  // ─────────────────────────────────────────────
  // Token view (no allocations)
  // ─────────────────────────────────────────────
  struct StrView {
    const char* p;
    uint16_t    n;
    constexpr StrView(const char* data = nullptr, uint16_t length = 0)
      : p(data), n(length) {}
    bool empty() const { return n == 0; }
  };

  // Pre-dispatch hook: return true if handled (and no further dispatch)
  using PreDispatchFn = bool (*)(const char* line, Stream& out);

  // Globals: "CMD" (no args)
  using GlobalFn = bool (*)(Stream& out);
  struct GlobalCmd {
    const char* name;
    GlobalFn    fn;
    using FnEx = bool (*)(void* userData, Stream& out);
    using FnArgs = bool (*)(void* userData, const char* args, Stream& out);
    FnEx        fnEx = nullptr;
    FnArgs      fnArgs = nullptr;
    void*       userData = nullptr;
    GlobalCmd() : name(nullptr), fn(nullptr) {}
    GlobalCmd(const char* commandName, GlobalFn commandFn)
      : name(commandName), fn(commandFn) {}
  };

  // ─────────────────────────────────────────────
  // Selector support
  // ─────────────────────────────────────────────
  using SelectorParseFn = bool (*)(StrView tok, uint8_t& idx0); // ex: "S1:T1" -> idx0
  using SelectorParseFnEx = bool (*)(void* userData, StrView tok, uint8_t& idx0);

  struct SelectorSpec {
    const char* base;   // ex: "P"
    uint8_t     min1;   // ex: 1
    uint8_t     max1;   // ex: 16
  };

  // ─────────────────────────────────────────────
  // Field / Commands (KV + VERB unified)
  // ─────────────────────────────────────────────
  struct Ctx {
    Stream& out;

    // object identity
    const char* objName;
    uint8_t     objIdx0;

    // sub identity (optional)
    const char* subName;   // nullptr if none

    // selector (optional)
    bool        hasImplicitSelector;
    uint8_t     implicitKeyIdx0;

    // command mode
    bool        isQuery;
    bool        isBatch;
    uint16_t    segIndex;  // segment index in batch line

    // MiniCli2 metadata. Legacy callbacks may ignore these members.
    const char* fieldName = nullptr;
    void*       fieldUserData = nullptr;

    Ctx(Stream& output, const char* objectName, uint8_t objectIndex,
        const char* subObject, bool implicitSelector, uint8_t selectorIndex,
        bool query, bool batch, uint16_t segment)
      : out(output), objName(objectName), objIdx0(objectIndex), subName(subObject),
        hasImplicitSelector(implicitSelector), implicitKeyIdx0(selectorIndex),
        isQuery(query), isBatch(batch), segIndex(segment) {}
  };

  using ApplyKVFn   = bool (*)(Ctx& ctx, StrView val, bool& changed);
  using ApplyKVExFn = bool (*)(Ctx& ctx, uint8_t keyIdx0, StrView val, bool& changed);

  // VERB: receives "args" (rest of segment after the verb token)
  using ApplyVerbFn = bool (*)(Ctx& ctx, StrView args, bool& changed);

  enum FieldKind : uint8_t { FK_KV = 0, FK_KVEX = 1, FK_VERB = 2 };

  struct Field {
    const char* key;
    FieldKind   kind;

    // KV (non-indexed)
    ApplyKVFn   kv = nullptr;

    // KV indexed (KEY<n>=VAL or implicit selector)
    ApplyKVExFn kvEx = nullptr;
    uint8_t     keyMin1 = 0;   // 0 => not indexable
    uint8_t     keyMax1 = 0;

    // VERB
    ApplyVerbFn verb = nullptr;

    // Optional metadata used by declarative facades such as MiniCli2.
    void* userData = nullptr;

    Field() : key(nullptr), kind(FK_KV) {}
    Field(const char* fieldKey, FieldKind fieldKind,
          ApplyKVFn applyKv = nullptr, ApplyKVExFn applyKvEx = nullptr,
          uint8_t minimumIndex = 0, uint8_t maximumIndex = 0,
          ApplyVerbFn applyVerb = nullptr, void* data = nullptr)
      : key(fieldKey), kind(fieldKind), kv(applyKv), kvEx(applyKvEx),
        keyMin1(minimumIndex), keyMax1(maximumIndex), verb(applyVerb),
        userData(data) {}
  };

  using QueryFn     = void (*)(uint8_t objIdx0, Stream& out);
  using QueryFnEx   = void (*)(void* userData, uint8_t objIdx0, Stream& out);
  using PostApplyFn = void (*)(uint8_t objIdx0, Stream& out);
    // Hook appelé après TOUTE commande valide (OK), même si unchanged.
  using OkHook = void (*)(uint8_t objIdx0, Stream& out);
  using OkHookEx = void (*)(void* userData, uint8_t objIdx0, Stream& out);
  void setOkHook(OkHook fn) { _okHook = fn; _okHookEx = nullptr; _okUserData = nullptr; }
  void setOkHookEx(OkHookEx fn, void* userData) {
    _okHook = nullptr; _okHookEx = fn; _okUserData = userData;
  }
  

  struct SubSpec {
    const char*  name;
    const Field* fields;
    uint8_t      fieldCount;

    // limit per command for this sub
    uint8_t      maxKvPerCmd;      // 255 = unlimited
    const SelectorSpec* selector;  // nullptr => none
  };

  struct ObjectSpec {
    const char*  name;
    bool         indexed;
    uint8_t      idxMin1;
    uint8_t      idxMax1;

    uint16_t     flags;

    QueryFn      onQuery;
    PostApplyFn  postApply;

    const Field* fields;
    uint8_t      fieldCount;

    const SubSpec* subs;
    uint8_t        subCount;

    SelectorParseFn selectorParse;   // used if OBJ_ALLOW_SELECTOR
    uint8_t         maxKvPerCmd=1 ;    // 255 = unlimited

    // Optional extended query and metadata. Appended for source compatibility
    // with existing aggregate declarations.
    QueryFnEx       onQueryEx = nullptr;
    QueryFnEx       onQueryAllBeginEx = nullptr; // optional prelude for aggregate OBJ?
    void*           userData = nullptr;
    SelectorParseFnEx selectorParseEx = nullptr;
    // 0 = no OBJ? aggregate query. >0 = OBJ? iterates query indices 0..count-1.
    uint8_t queryAllCount = 0;
    uint8_t queryAllStart0 = 0;

    ObjectSpec()
      : name(nullptr), indexed(false), idxMin1(1), idxMax1(1), flags(0),
        onQuery(nullptr), postApply(nullptr), fields(nullptr), fieldCount(0),
        subs(nullptr), subCount(0), selectorParse(nullptr) {}
    ObjectSpec(const char* objectName, bool isIndexed,
               uint8_t minimumIndex, uint8_t maximumIndex,
               uint16_t objectFlags, QueryFn query, PostApplyFn afterApply,
               const Field* objectFields, uint8_t objectFieldCount,
               const SubSpec* objectSubs, uint8_t objectSubCount,
               SelectorParseFn selector, uint8_t maximumKv = 1)
      : name(objectName), indexed(isIndexed), idxMin1(minimumIndex),
        idxMax1(maximumIndex), flags(objectFlags), onQuery(query),
        postApply(afterApply), fields(objectFields), fieldCount(objectFieldCount),
        subs(objectSubs), subCount(objectSubCount), selectorParse(selector),
        maxKvPerCmd(maximumKv) {}
  };

  // ─────────────────────────────────────────────
  // API
  // ─────────────────────────────────────────────
  MiniCli();

  void begin(Stream& in, Stream& out);

  void setPreDispatch(PreDispatchFn fn);
  void setGlobals(const GlobalCmd* cmds, uint8_t count);
  void setObjects(const ObjectSpec* objs, uint8_t count);

  void tick();
  void handleLine(const char* line);

  // ─────────────────────────────────────────────
  // Parse helpers (legacy-style)
  // ─────────────────────────────────────────────
  static bool parseU32(const char* s, uint32_t& out);
  static bool parseBool01(const char* s, bool& out);

  static bool parseU16Range(const char* s, uint16_t& out,
                            uint16_t minv, uint16_t maxv,
                            Stream& outS, const __FlashStringHelper* err);

  static bool parseU8Max(const char* s, uint8_t& out,
                         uint8_t maxv,
                         Stream& outS, const __FlashStringHelper* err);

  static bool parseBool01OrErr(const char* s, bool& out,
                               Stream& outS, const __FlashStringHelper* err);

  struct EnumItem { const char* name; uint32_t value; };
  static bool parseEnumU32(const char* s, const EnumItem* items, uint8_t count, uint32_t& out);
  static void printEnumList(const EnumItem* items, uint8_t count, Stream& outS);
  static bool parseEnumU32OrErr(const char* s,
                                const EnumItem* items, uint8_t count,
                                uint32_t& out,
                                Stream& outS, const __FlashStringHelper* errPrefix);

  static bool parseMxCy(const char* s,
                        uint8_t mMin, uint8_t mMax,
                        uint8_t cMin, uint8_t cMax,
                        uint8_t& mIdx0,
                        uint8_t& c1based);

  static bool parsePrefixU8(const char* s,
                            const char* prefix,
                            uint8_t minv, uint8_t maxv,
                            uint8_t& out);

private:
  static constexpr size_t BUF_SZ = 160;

  Stream* _in  = nullptr;
  Stream* _out = nullptr;

  PreDispatchFn     _pre          = nullptr;
  const GlobalCmd*  _globals      = nullptr;
  uint8_t           _globalsCount = 0;

  const ObjectSpec* _objs      = nullptr;
  uint8_t           _objsCount = 0;
  OkHook _okHook = nullptr;
  OkHookEx _okHookEx = nullptr;
  void* _okUserData = nullptr;

  char   _buf[BUF_SZ];
  size_t _n = 0;

  // ─────────────────────────────────────────────
  // Internal parsing
  // ─────────────────────────────────────────────
  struct TokenStream {
    const char* p;

    explicit TokenStream(const char* s) : p(s ? s : "") {}

    static bool isSpace(char c) { return (c==' ' || c=='\t' || c=='\r' || c=='\n'); }

    void skipSpaces() { while (*p && isSpace(*p)) ++p; }

    // reads next token separated by spaces/tabs. Does NOT treat ';' as space.
    bool next(StrView& outTok) {
      skipSpaces();
      if (!*p) { outTok = {}; return false; }
      const char* s = p;
      uint16_t n = 0;
      while (*p && !isSpace(*p)) { ++p; ++n; }
      outTok = { s, n };
      return n > 0;
    }

    // remaining (trim-left)
    StrView rest() {
      skipSpaces();
      const char* s = p;
      uint16_t n = 0;
      while (s[n]) ++n;
      return { s, n };
    }
  };

  // utils
  static void trimRightInPlace(char* s);
  static const char* trimLeftPtr(const char* p);
  static bool streqi(StrView a, const char* b);
  static bool streqi_cstr(const char* a, const char* b);
  static bool startsWithI_cstr(const char* s, const char* pfx);

  static bool splitKeyVal(StrView tok, StrView& key, StrView& val);
  static bool splitKeyIndexed(StrView keyIn, StrView& base, uint8_t& idx1); // KEY<d> or KEY(<d>)
  static bool parseImplicitSelectorToken(StrView tok, const SelectorSpec* ss, uint8_t& idx0);

  // errors
  static void emitErr(Stream& out, const char* objName, ErrCode code, StrView detailTok = StrView{nullptr, 0});
  static const char* errName(ErrCode c);

  // dispatch
  bool tryGlobal(StrView head, const char* args);
  static void runQuery(const ObjectSpec* spec, uint8_t idx0, Stream& out);
  static void runQueryAll(const ObjectSpec* spec, Stream& out);
  void emitOk(uint8_t idx0);
  const ObjectSpec* findObjectSpec(StrView head) const;
  bool parseObjectHead(const ObjectSpec* spec, StrView head, uint8_t& idx0, bool& headHadIndex) const;

  // single segment execution
  void execSegment(const char* seg, uint16_t segIndex, bool isBatch, uint16_t& okCnt, uint16_t& errCnt);
  void execObject(const ObjectSpec* spec, uint8_t idx0, TokenStream& ts, bool inlineQuery, uint16_t segIndex, bool isBatch, uint16_t& okCnt, uint16_t& errCnt);
};
