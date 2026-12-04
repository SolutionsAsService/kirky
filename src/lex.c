#include "ky.h"

static int is_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static int is_digit(char c) { return c >= '0' && c <= '9'; }
static int hexv(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static const struct { const char *s; int op; } OPS[] = {
  {"...", P_ELLIPSIS}, {"..=", P_DOTDOTEQ}, {"..", P_DOTDOT}, {"==", P_EQ}, {"!=", P_NE},
  {"<=", P_LE}, {">=", P_GE}, {"&&", P_ANDAND}, {"||", P_OROR}, {"<<", P_SHL}, {">>", P_SHR},
  {"->", P_ARROW}, {"+=", P_PLUSEQ}, {"-=", P_MINUSEQ}, {"*=", P_STAREQ}, {"/=", P_SLASHEQ},
  {"%=", P_PCTEQ}, {"&=", P_AMPEQ}, {"|=", P_PIPEEQ}, {"^=", P_CARETEQ},
  {"+", P_PLUS}, {"-", P_MINUS}, {"*", P_STAR}, {"/", P_SLASH}, {"%", P_PCT}, {"&", P_AMP},
  {"|", P_PIPE}, {"^", P_CARET}, {"~", P_TILDE}, {"!", P_BANG}, {"<", P_LT}, {">", P_GT},
  {"=", P_ASSIGN}, {"(", P_LP}, {")", P_RP}, {"{", P_LB}, {"}", P_RB}, {"[", P_LK}, {"]", P_RK},
  {",", P_COMMA}, {":", P_COLON}, {".", P_DOT}, {0, 0}
};

typedef struct { Token *t; int n, cap; } TL;
static void push(TL *l, Token t) {
  if (l->n == l->cap) {
    int cap = l->cap ? l->cap * 2 : 256;
    Token *nt = (Token *)ky_alloc(sizeof(Token) * (size_t)cap);
    if (l->t) ky_memcpy_(nt, l->t, sizeof(Token) * (size_t)l->n);
    l->t = nt; l->cap = cap;
  }
  l->t[l->n++] = t;
}

static int escape(const char *s, size_t n, size_t *j, int line) {
  /* s[*j] is the char after a backslash */
  char c = s[*j];
  if (c == 'x') {
    if (*j + 2 >= n) ky_fail(line, "bad \\x escape, that is cooked");
    int h1 = hexv(s[*j + 1]), h2 = hexv(s[*j + 2]);
    if (h1 < 0 || h2 < 0) ky_fail(line, "bad \\x escape, that is cooked");
    *j += 3;
    return h1 * 16 + h2;
  }
  *j += 1;
  switch (c) {
    case 'n': return 10; case 't': return 9; case 'r': return 13; case '0': return 0;
    case '\\': return 92; case '"': return 34; case '\'': return 39;
  }
  ky_fail(line, "unknown escape \\%c, no cap", c);
}

Token *ky_lex(const char *src, size_t n, int *ntok) {
  TL l = {0};
  size_t i = 0; int line = 1, depth = 0;
#define PUSHNL() do { if (depth == 0 && l.n && l.t[l.n - 1].kind != T_NL) { Token t = {0}; t.kind = T_NL; t.line = line; push(&l, t); } } while (0)
  while (i < n) {
    char c = src[i];
    if (c == '\n') { PUSHNL(); line++; i++; }
    else if (c == ' ' || c == '\t' || c == '\r') i++;
    else if (is_alpha(c)) {
      size_t j = i;
      while (j < n && (is_alpha(src[j]) || is_digit(src[j]))) j++;
      size_t wl = j - i;
      if (wl == 3 && ky_memeq(src + i, "ngl", 3)) {          /* line comment */
        i = j;
        while (i < n && src[i] != '\n') i++;
      } else if (wl == 4 && ky_memeq(src + i, "rant", 4)) {  /* block comment until tldr */
        i = j;
        int found = 0;
        while (i < n) {
          if (src[i] == '\n') line++;
          if (is_alpha(src[i]) && (i == 0 || !(is_alpha(src[i - 1]) || is_digit(src[i - 1])))) {
            size_t k = i;
            while (k < n && (is_alpha(src[k]) || is_digit(src[k]))) k++;
            if (k - i == 4 && ky_memeq(src + i, "tldr", 4)) { i = k; found = 1; break; }
            i = k;
          } else i++;
        }
        if (!found) ky_fail(line, "`rant` never hit its `tldr`");
      } else {
        Token t = {0}; t.kind = T_ID; t.line = line; t.s = ky_strndup(src + i, wl); t.len = (int)wl;
        push(&l, t); i = j;
      }
    } else if (is_digit(c)) {
      size_t j = i; Token t = {0}; t.line = line;
      if (c == '0' && j + 1 < n && (src[j + 1] == 'x' || src[j + 1] == 'X')) {
        j += 2; uint64_t v = 0; size_t s0 = j;
        while (j < n && (hexv(src[j]) >= 0 || src[j] == '_')) { if (src[j] != '_') v = v * 16 + (uint64_t)hexv(src[j]); j++; }
        if (j == s0) ky_fail(line, "hex number needs digits");
        t.kind = T_INT; t.u = v;
      } else if (c == '0' && j + 1 < n && (src[j + 1] == 'b' || src[j + 1] == 'B')) {
        j += 2; uint64_t v = 0; size_t s0 = j;
        while (j < n && (src[j] == '0' || src[j] == '1' || src[j] == '_')) { if (src[j] != '_') v = v * 2 + (uint64_t)(src[j] - '0'); j++; }
        if (j == s0) ky_fail(line, "binary number needs digits");
        t.kind = T_INT; t.u = v;
      } else {
        char tmp[80]; int tn = 0, isf = 0; uint64_t v = 0; int over = 0;
        while (j < n && (is_digit(src[j]) || src[j] == '_')) {
          if (src[j] != '_') { if (tn < 78) tmp[tn++] = src[j]; uint64_t dg = (uint64_t)(src[j] - '0'); if (v > (UINT64_MAX - dg) / 10) over = 1; v = v * 10 + dg; }
          j++;
        }
        if (j + 1 < n && src[j] == '.' && is_digit(src[j + 1])) {
          isf = 1; if (tn < 78) tmp[tn++] = '.'; j++;
          while (j < n && (is_digit(src[j]) || src[j] == '_')) { if (src[j] != '_' && tn < 78) tmp[tn++] = src[j]; j++; }
        }
        if (j < n && (src[j] == 'e' || src[j] == 'E') &&
            ((j + 1 < n && is_digit(src[j + 1])) || (j + 2 < n && (src[j + 1] == '+' || src[j + 1] == '-') && is_digit(src[j + 2])))) {
          isf = 1; if (tn < 78) tmp[tn++] = 'e'; j++;
          if (src[j] == '+' || src[j] == '-') { if (tn < 78) tmp[tn++] = src[j]; j++; }
          while (j < n && is_digit(src[j])) { if (tn < 78) tmp[tn++] = src[j]; j++; }
        }
        if (isf) {
          t.kind = T_FLOAT; t.s = ky_strndup(tmp, (size_t)tn); t.len = tn;
          t.f = ky_parse_double(tmp, (size_t)tn);
        } else {
          if (over) ky_fail(line, "that number is too big for even skibidi");
          t.kind = T_INT; t.u = v;
        }
      }
      push(&l, t); i = j;
    } else if (c == '"') {
      size_t j = i + 1; Buf b = {0};
      for (;;) {
        if (j >= n || src[j] == '\n') ky_fail(line, "unterminated yap string, finish your sentence");
        if (src[j] == '"') break;
        if (src[j] == '\\') { j++; if (j >= n) ky_fail(line, "unterminated yap string, finish your sentence"); bputc(&b, (char)escape(src, n, &j, line)); }
        else bputc(&b, src[j++]);
      }
      Token t = {0}; t.kind = T_STR; t.line = line; t.s = b.p ? b.p : ""; t.len = (int)b.n;
      push(&l, t); i = j + 1;
    } else if (c == '\'') {
      size_t j = i + 1; int v;
      if (j < n && src[j] == '\\') { j++; if (j >= n) ky_fail(line, "empty char literal"); v = escape(src, n, &j, line); }
      else if (j < n && src[j] != '\'' && src[j] != '\n') {
        unsigned char u = (unsigned char)src[j];
        if (u >= 0x80) ky_fail(line, "char literal must fit in one npc byte");
        v = u; j++;
      } else ky_fail(line, "empty char literal");
      if (j >= n || src[j] != '\'') ky_fail(line, "char literal needs a closing '");
      Token t = {0}; t.kind = T_CHAR; t.line = line; t.u = (uint64_t)v;
      push(&l, t); i = j + 1;
    } else {
      int k = 0;
      for (; OPS[k].s; k++) {
        size_t ol = ky_strlen(OPS[k].s);
        if (i + ol <= n && ky_memeq(src + i, OPS[k].s, ol)) break;
      }
      if (!OPS[k].s) ky_fail(line, "what is `%c` doing here, that is not kirky", c);
      int op = OPS[k].op; i += ky_strlen(OPS[k].s);
      if (op == P_LP || op == P_LK || op == P_LB) depth++;
      else if (op == P_RP || op == P_RK || op == P_RB) { if (depth) depth--; }
      if (op == P_COMMA && depth == 0) PUSHNL();
      else { Token t = {0}; t.kind = T_OP; t.op = op; t.line = line; push(&l, t); }
    }
  }
  PUSHNL();
  Token e = {0}; e.kind = T_EOF; e.line = line; push(&l, e);
  *ntok = l.n;
  return l.t;
}
