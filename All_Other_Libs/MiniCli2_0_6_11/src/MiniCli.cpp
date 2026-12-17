#include "MiniCli.h"
#include <string.h>
#include <stdlib.h>

MiniCli::MiniCli() { _buf[0] = 0; }

void MiniCli::begin(Stream& in, Stream& out) {
  _in = &in; _out = &out;
  _n = 0;
  _buf[0] = 0;
}

void MiniCli::setPreDispatch(PreDispatchFn fn) { _pre = fn; }
void MiniCli::setGlobals(const GlobalCmd* cmds, uint8_t count) { _globals = cmds; _globalsCount = count; }
void MiniCli::setObjects(const ObjectSpec* objs, uint8_t count) { _objs = objs; _objsCount = count; }

// ─────────────────────────────────────────────
// Legacy helpers
// ─────────────────────────────────────────────
bool MiniCli::parseU32(const char* s, uint32_t& out) {
  if (!s || !*s) return false;
  char* end = nullptr;
  out = strtoul(s, &end, 10);
  return end != s;
}

bool MiniCli::parseBool01(const char* s, bool& out) {
  uint32_t v;
  if (!parseU32(s, v) || v > 1) return false;
  out = (v != 0);
  return true;
}

bool MiniCli::parseU16Range(const char* s, uint16_t& out,
                            uint16_t minv, uint16_t maxv,
                            Stream& outS, const __FlashStringHelper* err) {
  uint32_t v = 0;
  if (!parseU32(s, v) || v < minv || v > maxv) {
    if (err) outS.println(err);
    return false;
  }
  out = (uint16_t)v;
  return true;
}

bool MiniCli::parseU8Max(const char* s, uint8_t& out,
                         uint8_t maxv,
                         Stream& outS, const __FlashStringHelper* err) {
  uint32_t v = 0;
  if (!parseU32(s, v) || v > maxv) {
    if (err) outS.println(err);
    return false;
  }
  out = (uint8_t)v;
  return true;
}

bool MiniCli::parseBool01OrErr(const char* s, bool& out,
                               Stream& outS, const __FlashStringHelper* err) {
  if (!parseBool01(s, out)) {
    if (err) outS.println(err);
    return false;
  }
  return true;
}

bool MiniCli::parseEnumU32(const char* s, const EnumItem* items, uint8_t count, uint32_t& out) {
  if (!s || !*s || !items || count == 0) return false;

  uint32_t v = 0;
  if (parseU32(s, v)) { out = v; return true; }

  for (uint8_t i = 0; i < count; i++) {
    if (items[i].name && streqi_cstr(s, items[i].name)) {
      out = items[i].value;
      return true;
    }
  }
  return false;
}

void MiniCli::printEnumList(const EnumItem* items, uint8_t count, Stream& outS) {
  if (!items || count == 0) return;
  for (uint8_t i = 0; i < count; i++) {
    outS.print(items[i].name ? items[i].name : "?");
    outS.print('=');
    outS.print(items[i].value);
    if (i + 1 < count) outS.print(F(" | "));
  }
}

bool MiniCli::parseEnumU32OrErr(const char* s,
                                const EnumItem* items, uint8_t count,
                                uint32_t& out,
                                Stream& outS, const __FlashStringHelper* errPrefix) {
  if (parseEnumU32(s, items, count, out)) return true;

  if (errPrefix) outS.print(errPrefix);
  outS.print(F(" (expected: "));
  printEnumList(items, count, outS);
  outS.println(F(")"));
  return false;
}

bool MiniCli::parseMxCy(const char* s,
                        uint8_t mMin, uint8_t mMax,
                        uint8_t cMin, uint8_t cMax,
                        uint8_t& mIdx0,
                        uint8_t& c1based) {
  if (!s || !*s) return false;

  if (s[0] != 'M' && s[0] != 'm') return false;
  s++;

  const char* colon = strchr(s, ':');
  if (!colon) return false;

  char mbuf[8];
  size_t ml = (size_t)(colon - s);
  if (ml == 0 || ml >= sizeof(mbuf)) return false;
  memcpy(mbuf, s, ml);
  mbuf[ml] = 0;

  uint32_t m = 0;
  if (!parseU32(mbuf, m)) return false;

  const char* p = colon + 1;
  if (*p != 'C' && *p != 'c') return false;
  p++;

  uint32_t c = 0;
  if (!parseU32(p, c)) return false;

  if (m < mMin || m > mMax) return false;
  if (c < cMin || c > cMax) return false;

  mIdx0 = (uint8_t)(m - 1);
  c1based = (uint8_t)c;
  return true;
}

bool MiniCli::parsePrefixU8(const char* s,
                            const char* prefix,
                            uint8_t minv, uint8_t maxv,
                            uint8_t& out) {
  if (!s || !*s || !prefix || !*prefix) return false;
  if (!startsWithI_cstr(s, prefix)) return false;

  uint32_t v = 0;
  if (!parseU32(s + strlen(prefix), v)) return false;
  if (v < minv || v > maxv) return false;

  out = (uint8_t)v;
  return true;
}

// ─────────────────────────────────────────────
// Utils
// ─────────────────────────────────────────────
void MiniCli::trimRightInPlace(char* s) {
  if (!s) return;
  size_t n = strlen(s);
  while (n > 0) {
    char c = s[n - 1];
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { s[n - 1] = 0; n--; }
    else break;
  }
}

const char* MiniCli::trimLeftPtr(const char* p) {
  if (!p) return "";
  while (*p && (*p==' ' || *p=='\t' || *p=='\r' || *p=='\n')) ++p;
  return p;
}

static inline char upc(char c) { return (c>='a' && c<='z') ? (char)(c - 32) : c; }

bool MiniCli::streqi(StrView a, const char* b) {
  if (!a.p || !b) return false;
  uint16_t i = 0;
  while (i < a.n && b[i]) {
    if (upc(a.p[i]) != upc(b[i])) return false;
    i++;
  }
  return (i == a.n && b[i] == 0);
}

bool MiniCli::streqi_cstr(const char* a, const char* b) {
  if (!a || !b) return false;
  while (*a && *b) {
    if (upc(*a++) != upc(*b++)) return false;
  }
  return (*a == 0 && *b == 0);
}

bool MiniCli::startsWithI_cstr(const char* s, const char* pfx) {
  if (!s || !pfx) return false;
  while (*pfx) {
    if (upc(*s++) != upc(*pfx++)) return false;
  }
  return true;
}

bool MiniCli::splitKeyVal(StrView tok, StrView& key, StrView& val) {
  key = {}; val = {};
  if (!tok.p || tok.n == 0) return false;
  for (uint16_t i = 0; i < tok.n; i++) {
    if (tok.p[i] == '=') {
      key = { tok.p, i };
      val = { tok.p + i + 1, (uint16_t)(tok.n - i - 1) };
      return (key.n > 0);
    }
  }
  return false;
}

// KEY<digits> or KEY(<digits>)
bool MiniCli::splitKeyIndexed(StrView keyIn, StrView& base, uint8_t& idx1) {
  base = {}; idx1 = 0;
  if (!keyIn.p || keyIn.n == 0) return false;

  // base = letters + underscore
  uint16_t i = 0;
  while (i < keyIn.n) {
    char c = keyIn.p[i];
    bool ok = ((c>='A'&&c<='Z') || (c>='a'&&c<='z') || c=='_');
    if (!ok) break;
    i++;
  }
  if (i == 0) return false;
  base = { keyIn.p, i };

  // KEY<digits>
  if (i < keyIn.n && keyIn.p[i] >= '0' && keyIn.p[i] <= '9') {
    uint32_t v = 0;
    for (; i < keyIn.n; i++) {
      char c = keyIn.p[i];
      if (c < '0' || c > '9') return false;
      v = v*10u + (uint32_t)(c - '0');
      if (v > 255u) return false;
    }
    if (v == 0) return false;
    idx1 = (uint8_t)v;
    return true;
  }

  // KEY(<digits>)
  if (i < keyIn.n && keyIn.p[i] == '(') {
    i++;
    uint32_t v = 0;
    bool any = false;
    for (; i < keyIn.n; i++) {
      char c = keyIn.p[i];
      if (c >= '0' && c <= '9') {
        any = true;
        v = v*10u + (uint32_t)(c - '0');
        if (v > 255u) return false;
        continue;
      }
      break;
    }
    if (!any) return false;
    if (i >= keyIn.n || keyIn.p[i] != ')') return false;
    i++;
    if (i != keyIn.n) return false;
    if (v == 0) return false;
    idx1 = (uint8_t)v;
    return true;
  }

  return false;
}

bool MiniCli::parseImplicitSelectorToken(StrView tok, const SelectorSpec* ss, uint8_t& idx0) {
  idx0 = 0;
  if (!ss || !ss->base || !*ss->base) return false;

  StrView base;
  uint8_t idx1 = 0;
  if (!splitKeyIndexed(tok, base, idx1)) return false;
  if (!streqi(base, ss->base)) return false;
  if (idx1 < ss->min1 || idx1 > ss->max1) return false;
  idx0 = (uint8_t)(idx1 - 1);
  return true;
}

// ─────────────────────────────────────────────
// Errors
// ─────────────────────────────────────────────
const char* MiniCli::errName(ErrCode c) {
  switch (c) {
    case ErrCode::OK: return "OK";
    case ErrCode::UNKNOWN_CMD: return "UNKNOWN_CMD";
    case ErrCode::BAD_OBJECT_INDEX: return "BAD_OBJECT_INDEX";
    case ErrCode::UNKNOWN_SUB: return "UNKNOWN_SUB";
    case ErrCode::BAD_TOKEN: return "BAD_TOKEN";
    case ErrCode::EXPECTED_KV: return "EXPECTED_KV";
    case ErrCode::VERB_NOT_ALLOWED: return "VERB_NOT_ALLOWED";
    case ErrCode::UNKNOWN_KEY: return "UNKNOWN_KEY";
    case ErrCode::KEY_NOT_INDEXABLE: return "KEY_NOT_INDEXABLE";
    case ErrCode::KEY_INDEX_OOR: return "KEY_INDEX_OOR";
    case ErrCode::TOO_MANY_KV: return "TOO_MANY_KV";
    case ErrCode::QMARK_MUST_BE_LAST: return "QMARK_MUST_BE_LAST";
    case ErrCode::BAD_SELECTOR: return "BAD_SELECTOR";
  }
  return "ERR";
}

void MiniCli::emitErr(Stream& out, const char* objName, ErrCode code, StrView detailTok) {
  out.print(F("ERR "));
  out.print(objName ? objName : "-");
  out.print(' ');
  out.print(errName(code));
  if (detailTok.p && detailTok.n) {
    out.print(F(" : "));
    // print token view
    for (uint16_t i = 0; i < detailTok.n; i++) out.print(detailTok.p[i]);
  }
  out.println();
}

// ─────────────────────────────────────────────
// tick / line handling (batch ';' ONLY here)
// ─────────────────────────────────────────────
void MiniCli::tick() {
  if (!_in || !_out) return;
  while (_in->available()) {
    char c = (char)_in->read();
    if (c == '\r') continue;
    if (c == '\n') {
      _buf[_n] = 0;
      trimRightInPlace(_buf);
      if (_n > 0) handleLine(_buf);
      _n = 0;
    } else if (_n + 1 < BUF_SZ) {
      _buf[_n++] = c;
    }
  }
}

void MiniCli::handleLine(const char* line) {
  if (!_out) return;

  // local modifiable copy (split in-place)
  char tmp[BUF_SZ];
  strncpy(tmp, line ? line : "", sizeof(tmp));
  tmp[sizeof(tmp) - 1] = 0;

  uint16_t okCnt = 0, errCnt = 0;
  uint16_t segIndex = 0;

  char* p = tmp;
  while (*p) {
    char* seg = p;
    while (*p && *p != ';') ++p;
    if (*p == ';') { *p = 0; ++p; }

    // trim seg
    const char* s = trimLeftPtr(seg);
    // right trim in place (safe: seg lives in tmp)
    trimRightInPlace((char*)s);

    if (!*s) { segIndex++; continue; }

    execSegment(s, segIndex, true, okCnt, errCnt);
    segIndex++;
  }

  if ((okCnt + errCnt) > 1) {
    _out->print(F("SUMMARY: "));
    _out->print(okCnt);
    _out->print(F(" OK / "));
    _out->print(errCnt);
    _out->println(F(" ERR"));
  }
}

// ─────────────────────────────────────────────
// Dispatch
// ─────────────────────────────────────────────
bool MiniCli::tryGlobal(StrView head, const char* args) {
  for (uint8_t i = 0; i < _globalsCount; i++) {
    if (_globals[i].name && streqi(head, _globals[i].name)) {
      if (_globals[i].fnArgs) return _globals[i].fnArgs(_globals[i].userData, args, *_out);
      if (_globals[i].fn) return _globals[i].fn(*_out);
      if (_globals[i].fnEx) return _globals[i].fnEx(_globals[i].userData, *_out);
      return false;
    }
  }
  return false;
}

void MiniCli::runQuery(const ObjectSpec* spec, uint8_t idx0, Stream& out) {
  if (!spec) return;
  if (spec->onQuery) spec->onQuery(idx0, out);
  else if (spec->onQueryEx) spec->onQueryEx(spec->userData, idx0, out);
}

void MiniCli::runQueryAll(const ObjectSpec* spec, Stream& out) {
  if (!spec || !spec->queryAllCount) return;
  if (spec->onQueryAllBeginEx) spec->onQueryAllBeginEx(spec->userData, spec->queryAllStart0, out);
  for (uint8_t i = 0; i < spec->queryAllCount; ++i) runQuery(spec, (uint8_t)(spec->queryAllStart0 + i), out);
}

void MiniCli::emitOk(uint8_t idx0) {
  if (!_out) return;
  if (_okHook) _okHook(idx0, *_out);
  else if (_okHookEx) _okHookEx(_okUserData, idx0, *_out);
}

const MiniCli::ObjectSpec* MiniCli::findObjectSpec(StrView head) const {
  for (uint8_t i = 0; i < _objsCount; i++) {
    const ObjectSpec& s = _objs[i];
    if (!s.name) continue;
    if (!s.indexed) {
      if (streqi(head, s.name)) return &s;
    } else {
      // indexed object: head must start with name (case-insensitive)
      // we accept "SERVO1" as head token; digits are parsed later
      if (startsWithI_cstr(head.p, s.name)) {
        // but ensure head token is at least the prefix
        // (StrView head may have extra suffix)
        return &s;
      }
    }
  }
  return nullptr;
}

bool MiniCli::parseObjectHead(const ObjectSpec* spec, StrView head, uint8_t& idx0, bool& headHadIndex) const {
  idx0 = 0;
  headHadIndex = false;
  if (!spec) return false;
  if (!spec->indexed) return true;

  const char* name = spec->name;
  size_t nl = strlen(name);

  if (head.n < nl) return false;

  // verify prefix equals name (case-insensitive)
  for (size_t i = 0; i < nl; i++) {
    if (upc(head.p[i]) != upc(name[i])) return false;
  }

  // parse digits suffix
  uint32_t n = 0;
  size_t i = nl;
  while (i < head.n && head.p[i] >= '0' && head.p[i] <= '9') {
    headHadIndex = true;
    n = n * 10u + (uint32_t)(head.p[i] - '0');
    i++;
  }
  // any extra non-digit => invalid
  if (i != head.n) return false;

  if (!headHadIndex) {
    // no digits: allow ONLY if object-level selector is supported.
    // We'll use idx0=255 as a sentinel meaning: "index must be provided by selectorParse".
    if ((spec->flags & OBJ_ALLOW_SELECTOR) && (spec->selectorParse || spec->selectorParseEx)) {
      idx0 = 255;
      return true;
    }
    return false;
  }

  if (n < spec->idxMin1 || n > spec->idxMax1) return false;
  idx0 = (uint8_t)(n - 1);
  return true;
}

// ─────────────────────────────────────────────
// Execute one segment (one command)
// ─────────────────────────────────────────────
void MiniCli::execSegment(const char* seg, uint16_t segIndex, bool isBatch, uint16_t& okCnt, uint16_t& errCnt) {
  if (!_out) return;

  const char* line = trimLeftPtr(seg);
  if (!*line) return;

  // Pre-dispatch hook (treated as OK if handled)
  if (_pre && _pre(line, *_out)) {
    okCnt++;
    emitOk(255);  // commande globale / hors-objet
    return;
  }

  TokenStream ts(line);
  StrView head;
  if (!ts.next(head)) return;

  // inline query on HEAD? (OBJ?)
  bool inlineQuery = false;
  if (head.n >= 2 && head.p[head.n - 1] == '?') {
    inlineQuery = true;
    head.n -= 1;
  }

  // globals
  if (tryGlobal(head, ts.rest().p)) {
    okCnt++;
    emitOk(255);  // global
    return;
  }

  // object
  const ObjectSpec* spec = findObjectSpec(head);
  if (!spec) {
    emitErr(*_out, "-", ErrCode::UNKNOWN_CMD, head);
    errCnt++;
    return;
  }

  // v0.6: bare aggregate query. Examples: SERVO? or SX?.
  // The schema decides how many logical instances are queryable.
  if (inlineQuery && spec->queryAllCount && streqi(head, spec->name)) {
    StrView rem = ts.rest();
    if (!rem.empty()) {
      emitErr(*_out, spec->name, ErrCode::QMARK_MUST_BE_LAST, rem);
      errCnt++;
      return;
    }
    runQueryAll(spec, *_out);
    okCnt++;
    emitOk(255);
    return;
  }

  uint8_t idx0 = 0;
  bool headHadIndex = false;
  if (spec->indexed) {
    if (!parseObjectHead(spec, head, idx0, headHadIndex)) {
      emitErr(*_out, spec->name, ErrCode::BAD_OBJECT_INDEX, head);
      errCnt++;
      return;
    }
  } else {
    idx0 = 0;
  }

  // If inline query not allowed by flags, treat as unknown command style
  if (inlineQuery && !(spec->flags & OBJ_ALLOW_QUERY_INLINE)) {
    emitErr(*_out, spec->name, ErrCode::UNKNOWN_CMD, head);
    errCnt++;
    return;
  }

  execObject(spec, idx0, ts, inlineQuery, segIndex, isBatch, okCnt, errCnt);
}

void MiniCli::execObject(const ObjectSpec* spec, uint8_t idx0, TokenStream& ts, bool inlineQuery, uint16_t segIndex, bool isBatch, uint16_t& okCnt, uint16_t& errCnt) {
  // Default field set (object-level)
  const Field* fields = spec->fields;
  uint8_t fieldCount  = spec->fieldCount;
  const SubSpec* activeSub = nullptr;

  bool changedAny = false;
  uint16_t localErr = 0;
  uint16_t localOk  = 0;

  // NEW: command-level OK (for READY hook)
  bool okThisCmd = false;

  // Build context
  Ctx ctx{ *_out, spec->name, idx0, nullptr, false, 0, inlineQuery, isBatch, segIndex };

  // ─────────────────────────────────────────────
  // SUBOBJ detection (if allowed)
  // ─────────────────────────────────────────────
  if ((spec->flags & OBJ_ALLOW_SUBS) && spec->subs && spec->subCount) {
    // peek next token; if it is not KV and matches sub name, select it
    const char* save = ts.p;
    StrView t0;
    if (ts.next(t0)) {
      // not KV token => candidate sub
      StrView k, v;
      if (!splitKeyVal(t0, k, v)) {
        bool subQuery = false;
        if ((spec->flags & OBJ_ALLOW_QUERY_INLINE) && t0.n && t0.p[t0.n - 1] == '?') {
          subQuery = true;
          t0.n -= 1;
        }
        for (uint8_t i = 0; i < spec->subCount; i++) {
          if (spec->subs[i].name && streqi(t0, spec->subs[i].name)) {
            activeSub = &spec->subs[i];
            fields = activeSub->fields;
            fieldCount = activeSub->fieldCount;
            ctx.subName = activeSub->name;

            if (subQuery) {
              // must be last
              StrView rem = ts.rest();
              if (!rem.empty()) {
                emitErr(*_out, spec->name, ErrCode::QMARK_MUST_BE_LAST, rem);
                errCnt++; return;
              }
              runQuery(spec, idx0, *_out);
              okCnt++;
              emitOk(idx0);
              return;
            }
            break;
          }
        }
        if (!activeSub) {
          // token was not a sub => rewind
          ts.p = save;
        }
      } else {
        // was KV => rewind
        ts.p = save;
      }
    } else {
      ts.p = save;
    }
  }

  // ─────────────────────────────────────────────
  // Implicit selector token (sub-level)
  // ─────────────────────────────────────────────
  if (activeSub && activeSub->selector) {
    const char* save = ts.p;
    StrView tsel;
    if (ts.next(tsel)) {
      StrView k, v;
      if (!splitKeyVal(tsel, k, v)) {
        uint8_t selIdx0 = 0;
        if (parseImplicitSelectorToken(tsel, activeSub->selector, selIdx0)) {
          ctx.hasImplicitSelector = true;
          ctx.implicitKeyIdx0 = selIdx0;
        } else {
          ts.p = save; // not a selector token
        }
      } else {
        ts.p = save;
      }
    } else {
      ts.p = save;
    }
  }

  // ─────────────────────────────────────────────
  // Object-level selectorParse (if allowed)
  // ─────────────────────────────────────────────
    if ((spec->flags & OBJ_ALLOW_SELECTOR) && (spec->selectorParse || spec->selectorParseEx)) {
    const char* save = ts.p;
    StrView tok;
    if (ts.next(tok)) {
      StrView k, v;
      if (!splitKeyVal(tok, k, v)) {
        bool selectorQuery = false;
        if ((spec->flags & OBJ_ALLOW_QUERY_INLINE) && tok.n && tok.p[tok.n - 1] == '?') {
          selectorQuery = true;
          tok.n -= 1;
        }

        uint8_t newIdx0 = 0;
        bool selectorOk = spec->selectorParse
          ? spec->selectorParse(tok, newIdx0)
          : spec->selectorParseEx(spec->userData, tok, newIdx0);
        if (selectorOk) {
          ctx.objIdx0 = idx0 = newIdx0;

          if (selectorQuery) {
            StrView rem = ts.rest();
            if (!rem.empty()) {
              emitErr(*_out, spec->name, ErrCode::QMARK_MUST_BE_LAST, rem);
              errCnt++; return;
            }
            runQuery(spec, idx0, *_out);
            okCnt++;
            emitOk(idx0);
            return;
          }
        } else {
          ts.p = save; // not a selector => rewind
        }
      } else {
        ts.p = save;
      }
    } else {
      ts.p = save;
    }
  }
    // ─────────────────────────────────────────────
  // Indexed object with no numeric index: selector is REQUIRED
  // idx0 == 255 means: parseObjectHead accepted "OBJ" without digits because selector is supported.
  // ─────────────────────────────────────────────
  if (spec->indexed && idx0 == 255) {
    emitErr(*_out, spec->name, ErrCode::BAD_SELECTOR, {});
    errCnt++;
    return;
  }

  // ─────────────────────────────────────────────
  // If inlineQuery (OBJ?), must be last
  // ─────────────────────────────────────────────
  if (inlineQuery) {
    StrView rem = ts.rest();
    if (!rem.empty()) {
      emitErr(*_out, spec->name, ErrCode::QMARK_MUST_BE_LAST, rem);
      errCnt++; return;
    }
    runQuery(spec, idx0, *_out);
    okCnt++;
    emitOk(idx0);
    return;
  }

 // ─────────────────────────────────────────────
// Parse tokens (KV or VERB)
// ─────────────────────────────────────────────
   uint8_t kvUsed = 0;

// Règle claire :
//  - sans OBJ_ALLOW_MULTI_KV => 1 KV max
//  - avec OBJ_ALLOW_MULTI_KV => maxKvPerCmd (obj ou sub)
   uint8_t maxKv = 1;
   if (spec->flags & OBJ_ALLOW_MULTI_KV) {
     maxKv = activeSub ? activeSub->maxKvPerCmd : spec->maxKvPerCmd;
     if (maxKv == 0) maxKv = 1; // safety
    }
  StrView tok;
  bool anyToken = false;

  while (ts.next(tok)) {
    anyToken = true;

    StrView keyTok, valTok;
    const bool isKV = splitKeyVal(tok, keyTok, valTok);

    if (!isKV) {
      // VERB
      if (!(spec->flags & OBJ_ALLOW_BARE_VERB)) {
        emitErr(*_out, spec->name, ErrCode::VERB_NOT_ALLOWED, tok);
        localErr++;
        break;
      }

      // find verb field
      const Field* fv = nullptr;
      for (uint8_t i = 0; i < fieldCount; i++) {
        if (fields[i].kind == FK_VERB && fields[i].key && streqi(tok, fields[i].key)) {
          fv = &fields[i];
          break;
        }
      }
      if (!fv || !fv->verb) {
        emitErr(*_out, spec->name, ErrCode::UNKNOWN_KEY, tok);
        localErr++;
        break;
      }

      StrView args = ts.rest();
      bool changedThis = false;
      ctx.fieldName = fv->key;
      ctx.fieldUserData = fv->userData;
      if (fv->verb(ctx, args, changedThis)) {
        localOk++;
        if (changedThis) changedAny = true;
      } else {
        localErr++;
      }
      // verb consumes the rest of the segment by contract
      break;
    }

    // KV
    if (maxKv != 255 && kvUsed >= maxKv) {
      emitErr(*_out, spec->name, ErrCode::TOO_MANY_KV, tok);
      localErr++;
      continue;
    }

    // split key indexed?
    StrView base;
    uint8_t idx1 = 0;
    bool explicitIdx = splitKeyIndexed(keyTok, base, idx1);

    bool found = false;
    for (uint8_t i = 0; i < fieldCount; i++) {
      const Field& f = fields[i];
      if (!f.key) continue;
      StrView match = explicitIdx ? base : keyTok;
      if (!streqi(match, f.key)) continue;

      found = true;

      bool changedThis = false;
      bool ok = false;
      ctx.fieldName = f.key;
      ctx.fieldUserData = f.userData;

      if (explicitIdx) {
        if (!f.kvEx || f.keyMin1 == 0 || f.keyMax1 == 0) {
          emitErr(*_out, spec->name, ErrCode::KEY_NOT_INDEXABLE, keyTok);
          localErr++;
          ok = false;
        } else if (idx1 < f.keyMin1 || idx1 > f.keyMax1) {
          emitErr(*_out, spec->name, ErrCode::KEY_INDEX_OOR, keyTok);
          localErr++;
          ok = false;
        } else {
          ok = f.kvEx(ctx, (uint8_t)(idx1 - 1), valTok, changedThis);
        }

      } else if (ctx.hasImplicitSelector && f.kvEx && f.keyMin1 && f.keyMax1) {
        uint8_t idx0k = ctx.implicitKeyIdx0;
        uint8_t idx1k = (uint8_t)(idx0k + 1);
        if (idx1k < f.keyMin1 || idx1k > f.keyMax1) {
          emitErr(*_out, spec->name, ErrCode::KEY_INDEX_OOR, keyTok);
          localErr++;
          ok = false;
        } else {
          ok = f.kvEx(ctx, idx0k, valTok, changedThis);
        }

      } else {
        if (!f.kv) {
          emitErr(*_out, spec->name, ErrCode::EXPECTED_KV, keyTok);
          localErr++;
          ok = false;
        } else {
          ok = f.kv(ctx, valTok, changedThis);
        }
      }

      if (ok) {
        localOk++;
        kvUsed++;
        if (changedThis) changedAny = true;
      } else {
        localErr++;
      }

      break;
    }

    if (!found) {
      emitErr(*_out, spec->name, ErrCode::UNKNOWN_KEY, keyTok);
      localErr++;
    }
  }

  // postApply once (ONLY on change)
  if (changedAny && spec->postApply) spec->postApply(idx0, *_out);

  // Decide if this command is OK (for READY hook)
  // OK if: no errors AND (at least one success OR empty command)
  if (localErr == 0) {
    if (localOk > 0) okThisCmd = true;
    else if (!anyToken) okThisCmd = true; // legacy "do nothing" => OK
  }

  // update counts
  okCnt  += localOk;
  errCnt += localErr;

  // query after exec (legacy behavior switchable)
  if ((spec->flags & OBJ_QUERY_AFTER_EXEC) && (spec->onQuery || spec->onQueryEx)) {
    runQuery(spec, idx0, *_out);
  }

  // if this was a pure “do nothing” (no tokens, no query), consider ok
  if (!anyToken && localOk == 0 && localErr == 0) {
    okCnt++;
  }

  // OK hook: called once per successful command, even if unchanged
  if (okThisCmd) emitOk(idx0);
}
