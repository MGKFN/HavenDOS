#include "adblock.h"
#include <string.h>

void hb_shield_init(hb_shield *s) {
    memset(s, 0, sizeof *s); s->enabled = 1;
    hb_rule_add(s, "||doubleclick.net^");
    hb_rule_add(s, "||googlesyndication.com^");
    hb_rule_add(s, "||google-analytics.com^");
}
int hb_rule_add(hb_shield *s, const char *line) {
    if (!line || s->count >= HB_RULES) return 0;
    while (*line == ' ' || *line == '\t') ++line;
    if (!*line || *line == '!' || *line == '[' || strchr(line, '#')) return 0;
    hb_rule r; memset(&r, 0, sizeof r);
    if (!strncmp(line, "@@", 2)) { r.allow = 1; line += 2; }
    if (!strncmp(line, "||", 2)) { r.domain = 1; line += 2; }
    int n = 0;
    while (*line && *line != '^' && *line != '$' && *line != '\r' && *line != '\n') {
        if (n >= (int)sizeof r.pattern - 1 || *line == '*' || *line == '|' || (unsigned char)*line <= 32) return 0;
        char c = *line++;
        r.pattern[n++] = c >= 'A' && c <= 'Z' ? c + 32 : c;
    }
    if (!n) return 0;
    if (*line == '^') ++line;
    if (*line == '$') {
        ++line;
        if (strncmp(line, "third-party", 11)) return 0;
        line += 11; r.third = 1;
    }
    while (*line == '\r' || *line == '\n') ++line;
    if (*line) return 0;
    if (r.domain) for (int i = 0; i < n; ++i)
        if (!((r.pattern[i] >= 'a' && r.pattern[i] <= 'z') ||
              (r.pattern[i] >= '0' && r.pattern[i] <= '9') ||
              r.pattern[i] == '.' || r.pattern[i] == '-')) return 0;
    s->rules[s->count++] = r; return 1;
}
int hb_site_exempt(hb_shield *s, const char *host, int exempt) {
    if (!host || !*host || strlen(host) >= 128) return 0;
    for (int i = 0; i < s->nexempt; ++i) if (!strcmp(s->exempt[i], host)) {
        if (!exempt) { --s->nexempt; strcpy(s->exempt[i], s->exempt[s->nexempt]); }
        return 1;
    }
    if (!exempt) return 1;
    if (s->nexempt >= 32) return 0;
    strcpy(s->exempt[s->nexempt++], host); return 1;
}
static int matches(const hb_rule *r, const hb_url *u) {
    if (r->domain) return hb_domain_match(u->host, r->pattern);
    for (const char *p = u->full; *p; ++p) {
        const char *a = p, *b = r->pattern;
        while (*a && *b) {
            char c = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a;
            if (c != *b) break;
            ++a; ++b;
        }
        if (!*b) return 1;
    }
    return 0;
}
const char *hb_block(hb_shield *s, const hb_url *u, const hb_url *page) {
    if (!s->enabled) return 0;
    if (page) for (int i = 0; i < s->nexempt; ++i)
        if (!strcmp(s->exempt[i], page->host)) return 0;
    int third = page && strcmp(page->host, u->host);
    for (int i = 0; i < s->count; ++i) {
        hb_rule *r = &s->rules[i];
        if (r->allow && (!r->third || third) && matches(r, u)) return 0;
    }
    for (int i = 0; i < s->count; ++i) {
        hb_rule *r = &s->rules[i];
        if (!r->allow && (!r->third || third) && matches(r, u)) {
            ++s->blocked; return r->pattern;
        }
    }
    if (third && s->third_party) { ++s->blocked; return "Third-party request"; }
    return 0;
}
