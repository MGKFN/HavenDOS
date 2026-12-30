/*
 * boot_lang.c — TechHaven H Language v0.2.0 (HavenCode)
 * HavenDOS v0.7.0
 *
 * New in v0.2.0:
 *   readfile path var   — read file contents into a string variable
 *   writefile path val  — write a string value to a file
 *   exists path var     — set var to 1 if file exists, 0 otherwise
 *
 * BOOT is a simple imperative language for HavenDOS scripting.
 *
 * Syntax overview:
 *   var x = 10
 *   var name = "hello"
 *   print "text"
 *   println x
 *   x = x + 1
 *   if x > 5 then ... end
 *   while x < 10 do ... end
 *   input x
 *   rem this is a comment
 *
 * Types: integer, string (stored in same slot, int flag distinguishes)
 * Operators: + - * / % == != < > <= >=
 * Built-ins: print, println, input, clear, wait, abs, len
 */

#include "../include/string.h"
#include "../include/types.h"
#include "../include/vga.h"

extern void sleep_ms(uint32_t);
extern int  keyboard_waitchar(void);
extern int  vfs_read(const char*, char*, uint32_t);
extern int  vfs_write(const char*, const char*, uint32_t);
extern int  vfs_exists(const char*);
extern void utoa(uint32_t, char*, int);
extern void itoa(int, char*, int);

/* ================================================================
   LEXER
   ================================================================ */

typedef enum {
    TK_EOF=0, TK_NEWLINE,
    TK_NUM, TK_STR, TK_IDENT,
    TK_PLUS, TK_MINUS, TK_STAR, TK_SLASH, TK_PERCENT,
    TK_EQ, TK_NEQ, TK_LT, TK_GT, TK_LE, TK_GE,
    TK_ASSIGN,
    TK_LP, TK_RP,           /* v0.9.19.6: brackets; they were skipped */
    /* keywords */
    TK_VAR, TK_PRINT, TK_PRINTLN, TK_INPUT,
    TK_IF, TK_THEN, TK_ELSE, TK_END,
    TK_WHILE, TK_DO,
    TK_REM, TK_CLEAR, TK_WAIT,
    TK_AND, TK_OR, TK_NOT,
    TK_ABS, TK_LEN, TK_STR_KW,
    TK_STOP,
    TK_READFILE, TK_WRITEFILE, TK_EXISTS,
} tok_t;

#define BOOT_SRC_MAX  32768
#define BOOT_VARS     32
#define BOOT_STRVAL   64

static char g_src[BOOT_SRC_MAX];
static int  g_src_len;
static int  g_pos;           /* current char position */
static int  g_line;

/* current token */
static tok_t g_tok;
static int   g_tok_int;
static char  g_tok_str[BOOT_STRVAL];

/* string pool for runtime string values */

/* variable storage */
typedef struct {
    char name[24];
    int  is_str;   /* 0=int, 1=string */
    int  ival;
    char sval[BOOT_STRVAL];
} boot_var_t;

static boot_var_t g_vars[BOOT_VARS];
static int        g_var_count = 0;

/* error state */
static int  g_error = 0;
static char g_errmsg[80];

static void boot_err(const char *msg){
    g_error = 1;
    strncpy(g_errmsg, msg, 79);
}

/* ── Lexer helpers ─────────────────────────────────────────────── */

static char lc(void){ return g_pos < g_src_len ? g_src[g_pos] : 0; }
static void adv(void){ if(g_pos < g_src_len) g_pos++; }

static int is_alpha(char c){ return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'; }
static int is_digit(char c){ return c>='0'&&c<='9'; }
static int is_alnum(char c){ return is_alpha(c)||is_digit(c); }

static void skip_ws(void){
    while(lc()==' '||lc()=='\t') adv();
}

static void next_token(void){
    if(g_error){ g_tok=TK_EOF; return; }
restart:
    skip_ws();
    char c = lc();
    if(!c){ g_tok=TK_EOF; return; }

    /* newline */
    if(c=='\n'||c=='\r'){
        while(lc()=='\n'||lc()=='\r'){ if(lc()=='\n') g_line++; adv(); }
        g_tok=TK_NEWLINE; return;
    }

    /* comment: rem ... or # ... */
    if(c=='#'){ while(lc()&&lc()!='\n') adv(); goto restart; }

    /* string literal */
    if(c=='"'){
        adv(); int i=0;
        while(lc()&&lc()!='"'&&i<BOOT_STRVAL-1){
            g_tok_str[i++]=lc(); adv();
        }
        g_tok_str[i]=0;
        if(lc()=='"') adv();
        g_tok=TK_STR; return;
    }

    /* number */
    /* v0.9.19.6: digits only. "-1" was one number here, so n-1 read as n
       and then a stray -1; the minus is parse_primary()'s */
    if(is_digit(c)){
        int v=0;
        while(is_digit(lc())){ v=(int)((uint32_t)v*10u+(uint32_t)(lc()-'0')); adv(); }
        g_tok_int=v;
        g_tok=TK_NUM; return;
    }

    /* operators */
    if(c=='+'){ adv(); g_tok=TK_PLUS;  return; }
    if(c=='-'){ adv(); g_tok=TK_MINUS; return; }
    if(c=='*'){ adv(); g_tok=TK_STAR;  return; }
    if(c=='/'){ adv(); g_tok=TK_SLASH; return; }
    if(c=='%'){ adv(); g_tok=TK_PERCENT; return; }
    if(c=='('){ adv(); g_tok=TK_LP; return; }
    if(c==')'){ adv(); g_tok=TK_RP; return; }
    if(c=='='){ adv();
        if(lc()=='='){ adv(); g_tok=TK_EQ; }
        else g_tok=TK_ASSIGN;
        return;
    }
    if(c=='!'){ adv();
        if(lc()=='='){ adv(); g_tok=TK_NEQ; }
        else { boot_err("expected != "); }
        return;
    }
    if(c=='<'){ adv();
        if(lc()=='='){ adv(); g_tok=TK_LE; }
        else g_tok=TK_LT;
        return;
    }
    if(c=='>'){ adv();
        if(lc()=='='){ adv(); g_tok=TK_GE; }
        else g_tok=TK_GT;
        return;
    }

    /* identifier / keyword */
    if(is_alpha(c)){
        int i=0;
        while(is_alnum(lc())&&i<23){ g_tok_str[i++]=lc(); adv(); }
        g_tok_str[i]=0;
        /* keyword table */
        if(strcmp(g_tok_str,"var")==0)     { g_tok=TK_VAR;     return; }
        if(strcmp(g_tok_str,"print")==0)   { g_tok=TK_PRINT;   return; }
        if(strcmp(g_tok_str,"println")==0) { g_tok=TK_PRINTLN; return; }
        if(strcmp(g_tok_str,"input")==0)   { g_tok=TK_INPUT;   return; }
        if(strcmp(g_tok_str,"if")==0)      { g_tok=TK_IF;      return; }
        if(strcmp(g_tok_str,"then")==0)    { g_tok=TK_THEN;    return; }
        if(strcmp(g_tok_str,"else")==0)    { g_tok=TK_ELSE;    return; }
        if(strcmp(g_tok_str,"end")==0)     { g_tok=TK_END;     return; }
        if(strcmp(g_tok_str,"while")==0)   { g_tok=TK_WHILE;   return; }
        if(strcmp(g_tok_str,"do")==0)      { g_tok=TK_DO;      return; }
        if(strcmp(g_tok_str,"rem")==0)     { while(lc()&&lc()!='\n')adv(); g_tok=TK_NEWLINE; return; }
        if(strcmp(g_tok_str,"clear")==0)   { g_tok=TK_CLEAR;   return; }
        if(strcmp(g_tok_str,"wait")==0)    { g_tok=TK_WAIT;    return; }
        if(strcmp(g_tok_str,"and")==0)     { g_tok=TK_AND;     return; }
        if(strcmp(g_tok_str,"or")==0)      { g_tok=TK_OR;      return; }
        if(strcmp(g_tok_str,"not")==0)     { g_tok=TK_NOT;     return; }
        if(strcmp(g_tok_str,"abs")==0)     { g_tok=TK_ABS;     return; }
        if(strcmp(g_tok_str,"len")==0)     { g_tok=TK_LEN;     return; }
        if(strcmp(g_tok_str,"str")==0)     { g_tok=TK_STR_KW;  return; }
        if(strcmp(g_tok_str,"stop")==0)     { g_tok=TK_STOP;     return; }
        if(strcmp(g_tok_str,"readfile")==0) { g_tok=TK_READFILE;  return; }
        if(strcmp(g_tok_str,"writefile")==0){ g_tok=TK_WRITEFILE; return; }
        if(strcmp(g_tok_str,"exists")==0)   { g_tok=TK_EXISTS;    return; }
        g_tok=TK_IDENT; return;
    }

    /* unknown - skip */
    adv(); goto restart;
}

/* ── Variable lookup/set ──────────────────────────────────────── */

static boot_var_t *var_find(const char *name){
    for(int i=0;i<g_var_count;i++)
        if(strcmp(g_vars[i].name,name)==0) return &g_vars[i];
    return 0;
}

static boot_var_t *var_get_or_create(const char *name){
    boot_var_t *v = var_find(name);
    if(v) return v;
    if(g_var_count>=BOOT_VARS){ boot_err("too many variables"); return 0; }
    v = &g_vars[g_var_count++];
    strncpy(v->name,name,23); v->name[23]=0;
    v->is_str=0; v->ival=0; v->sval[0]=0;
    return v;
}

/* ================================================================
   PARSER / EVALUATOR  (single-pass recursive descent)
   ================================================================ */

/* forward decls */
static void parse_stmts(int stop_on_else);
static int  parse_cond(void);

/* skip newlines between tokens */
static void skip_nl(void){
    while(g_tok==TK_NEWLINE && !g_error) next_token();
}

/* ── Expressions ───────────────────────────────────────────────────
   v0.9.19.6: ONE evaluator, for print, assignments, conditions and files.
   There were three: numbers, text, and print's own, and each knew only
   part of the language. `println "Line " + str(n)` always said 0, because
   str() was only read at the start of a value; brackets were skipped by
   the lexer, so (a+b)*2 was a+b*2; and `var s = "a" + b` kept only "a".

   A value is a number or text. + adds two numbers and joins as soon as
   either side is text; the rest is arithmetic, where text counts as its
   length, as it always did. */
typedef struct { int is_str, ival; char sval[BOOT_STRVAL]; } hval_t;
static int g_depth;                       /* brackets in brackets */

static void parse_expr(hval_t *o);

static int hv_int(const hval_t *v){ return v->is_str ? (int)strlen(v->sval) : v->ival; }
static void hv_to_str(hval_t *v){
    if(v->is_str) return;
    itoa(v->ival,v->sval,10); v->is_str=1;
}
static void hv_text(hval_t *v, const char *s){
    v->is_str=1; strncpy(v->sval,s,BOOT_STRVAL-1); v->sval[BOOT_STRVAL-1]=0;
}

static void parse_primary(hval_t *o){
    o->is_str=0; o->ival=0; o->sval[0]=0;
    if(g_error) return;
    if(g_depth>=24){ boot_err("too many brackets"); return; }
    g_depth++;
    switch(g_tok){
    case TK_NUM:   o->ival=g_tok_int; next_token(); break;
    case TK_STR:   hv_text(o,g_tok_str); next_token(); break;
    case TK_MINUS: next_token(); parse_primary(o); o->ival=-hv_int(o); o->is_str=0; break;
    case TK_LP:
        next_token(); parse_expr(o);
        if(g_tok==TK_RP) next_token();
        else if(!g_error) boot_err("expected )");
        break;
    case TK_ABS:   next_token(); parse_primary(o); o->ival=hv_int(o); o->is_str=0; if(o->ival<0) o->ival=-o->ival; break;
    case TK_LEN:   next_token(); parse_primary(o); hv_to_str(o); o->ival=(int)strlen(o->sval); o->is_str=0; break;
    case TK_STR_KW: next_token(); parse_primary(o); hv_to_str(o); break;
    case TK_IDENT: {
        boot_var_t *v=var_find(g_tok_str);
        next_token();
        if(v&&v->is_str) hv_text(o,v->sval);
        else if(v) o->ival=v->ival;
        break; }
    default: break;                       /* nothing there: 0, and whoever called reads on */
    }
    g_depth--;
}

static void parse_term(hval_t *o){
    parse_primary(o);
    while(!g_error && (g_tok==TK_STAR||g_tok==TK_SLASH||g_tok==TK_PERCENT)){
        tok_t op=g_tok; hval_t r;
        next_token(); parse_primary(&r);
        int a=hv_int(o), b=hv_int(&r);
        o->is_str=0;
        /* b==-1: the CPU faults on INT_MIN / -1 */
        if(op==TK_STAR) o->ival=(int)((uint32_t)a*(uint32_t)b);
        else if(op==TK_SLASH) o->ival=b==0?0:b==-1?(int)(0u-(uint32_t)a):a/b;
        else o->ival=(b==0||b==-1)?0:a%b;
    }
}

/* + or - and the next term, onto o */
static void add_term(hval_t *o){
    int minus=(g_tok==TK_MINUS); hval_t r;
    next_token(); parse_term(&r);
    if(g_error) return;
    if(minus){ o->ival=hv_int(o)-hv_int(&r); o->is_str=0; return; }
    if(!o->is_str && !r.is_str){ o->ival=(int)((uint32_t)o->ival+(uint32_t)r.ival); return; }
    hv_to_str(o); hv_to_str(&r);
    int l=(int)strlen(o->sval);
    strncpy(o->sval+l,r.sval,(size_t)(BOOT_STRVAL-1-l)); o->sval[BOOT_STRVAL-1]=0;
}
static void parse_expr(hval_t *o){
    parse_term(o);
    while(!g_error && (g_tok==TK_PLUS||g_tok==TK_MINUS)) add_term(o);
}
static int parse_expr_int(void){ hval_t v; parse_expr(&v); return hv_int(&v); }

static void h_puts(const char *s);
/* print: as parse_expr(), but what is joined goes out piece by piece, so a
   line may be longer than a variable can hold */
static void print_expr(void){
    hval_t v;
    if(g_tok==TK_NEWLINE||g_tok==TK_EOF||g_tok==TK_END||g_tok==TK_ELSE) return;   /* println alone: an empty line */
    parse_term(&v);
    while(!g_error && (g_tok==TK_PLUS||g_tok==TK_MINUS)){
        if(g_tok==TK_PLUS && v.is_str){ h_puts(v.sval); v.sval[0]=0; }
        add_term(&v);
    }
    if(g_error) return;
    hv_to_str(&v); h_puts(v.sval);
}

/* a file's name: one value, or a sum in brackets; readfile("A", v) too */
static void parse_path(hval_t *o){
    int br=(g_tok==TK_LP);
    if(br){ next_token(); parse_expr(o); if(g_tok==TK_RP) next_token(); }
    else parse_primary(o);
    hv_to_str(o);
}

static void var_put(boot_var_t *v, const hval_t *x){
    v->is_str=x->is_str; v->ival=x->ival; memcpy(v->sval,x->sval,BOOT_STRVAL);
}

/* ── Condition (returns 1=true, 0=false) ───────────────────────── */

static int is_cmp(tok_t t){ return t==TK_EQ||t==TK_NEQ||t==TK_LT||t==TK_GT||t==TK_LE||t==TK_GE; }

static int parse_cond_one(void){
    /* a bracket opens either a whole condition, (a > 1 and b < 2), or only a
       number, (a + 1) * 2 > 5: try the first, go back if it was the second */
    if(g_tok==TK_LP && !g_error && g_depth<24){
        int pos=g_pos, line=g_line;
        g_depth++;
        next_token();
        int r=parse_cond();
        g_depth--;
        if(!g_error && g_tok==TK_RP){
            next_token();
            if(!is_cmp(g_tok)&&g_tok!=TK_PLUS&&g_tok!=TK_MINUS&&g_tok!=TK_STAR&&g_tok!=TK_SLASH&&g_tok!=TK_PERCENT) return r;
        }
        g_error=0; g_errmsg[0]=0;
        g_pos=pos; g_line=line; g_tok=TK_LP;
    }
    hval_t a, b;
    parse_expr(&a);
    if(!is_cmp(g_tok)) return a.is_str ? a.sval[0]!=0 : a.ival!=0;   /* truthy */
    tok_t op=g_tok; next_token();
    parse_expr(&b);
    int d;
    if(a.is_str||b.is_str){ hv_to_str(&a); hv_to_str(&b); d=strcmp(a.sval,b.sval); }
    else d=a.ival<b.ival?-1:a.ival>b.ival;
    switch(op){
    case TK_EQ:  return d==0;
    case TK_NEQ: return d!=0;
    case TK_LT:  return d<0;
    case TK_GT:  return d>0;
    case TK_LE:  return d<=0;
    default:     return d>=0;
    }
}
static int parse_cond(void){
    if(g_tok==TK_NOT){ next_token(); return !parse_cond(); }
    int result=parse_cond_one();
    /* optional AND / OR chaining */
    while(!g_error){
        if(g_tok==TK_AND){ next_token(); int r2=parse_cond(); result=result&&r2; }
        else if(g_tok==TK_OR){ next_token(); int r2=parse_cond(); result=result||r2; }
        else break;
    }
    return result;
}

/* ── Skip a block until matching end/else ──────────────────────── */

static void skip_block(int stop_on_else){
    int depth=1;
    while(!g_error && g_tok!=TK_EOF){
        if(g_tok==TK_IF||g_tok==TK_WHILE) depth++;
        if(g_tok==TK_END){ depth--; if(depth==0){ next_token(); return; } }
        if(depth==1&&stop_on_else&&g_tok==TK_ELSE) return;
        next_token();
    }
}

/* ── Where a program prints and reads ───────────────────────────────
   v0.9.19.5: Haven Code runs H programs in its output panel, so what a
   program prints goes to whoever runs it. Nobody set: the screen. */

static void (*g_io_out)(const char *s, int n);
static int  (*g_io_in)(char *buf, int cap);      /* 0: the user cancelled */
static int  (*g_io_stop)(void);                  /* 1: the user wants it to end */
static int  g_stopped;

void boot_set_io(void (*out)(const char *, int), int (*in)(char *, int), int (*stop)(void)){
    g_io_out=out; g_io_in=in; g_io_stop=stop;
}
static void h_puts(const char *s){
    if(g_io_out) g_io_out(s,(int)strlen(s)); else vga_puts(s);
}
static void h_clear(void){
    if(g_io_out) g_io_out("\f",1); else vga_clear();
}
static void h_stop_now(void){ g_stopped=1; g_tok=TK_EOF; g_pos=g_src_len; }
static int h_stopped(void){
    if(!g_stopped && g_io_stop && g_io_stop()) h_stop_now();
    return g_stopped;
}
static void h_wait(int ms){
    if(ms<=0) return;
    if(!g_io_stop){ sleep_ms((uint32_t)ms); return; }
    while(ms>0 && !h_stopped()){ int n=ms>50?50:ms; sleep_ms((uint32_t)n); ms-=n; }
}

/* ── Input helper ──────────────────────────────────────────────── */

static void boot_input_line(char *buf, int max){
    int pos=0; buf[0]=0;
    if(g_io_in){
        if(!g_io_in(buf,max)){ buf[0]=0; h_stop_now(); }
        return;
    }
    vga_set_color(VGA_LIGHT_CYAN, VGA_BLACK);
    h_puts("? ");
    while(1){
        int c=keyboard_waitchar();
        if(c=='\n'||c=='\r'){ h_puts("\n"); break; }
        if((c=='\b'||c==127)&&pos>0){
            pos--; buf[pos]=0;
            h_puts("\b \b");
        } else if(c>=32&&c<127&&pos<max-1){
            buf[pos++]=c; buf[pos]=0;
            char ch[2]={c,0}; h_puts(ch);
        }
    }
    vga_set_color(VGA_WHITE, VGA_BLACK);
}

/* ── Statement parser ──────────────────────────────────────────── */

static void parse_stmts(int stop_on_else){
    while(!g_error && g_tok!=TK_EOF){
        skip_nl();
        if(g_tok==TK_EOF || g_tok==TK_END) return;
        if(stop_on_else && g_tok==TK_ELSE) return;

        /* var name = expr */
        if(g_tok==TK_VAR){
            next_token();
            if(g_tok!=TK_IDENT){ boot_err("expected var name"); return; }
            char name[24]; strncpy(name,g_tok_str,23); name[23]=0; next_token();
            if(g_tok!=TK_ASSIGN){ boot_err("expected ="); return; }
            next_token();
            boot_var_t *v=var_get_or_create(name);
            if(!v) return;
            { hval_t x; parse_expr(&x); if(!g_error) var_put(v,&x); }
            continue;
        }

        /* name = expr  (assignment without var) */
        if(g_tok==TK_IDENT){
            char name[24]; strncpy(name,g_tok_str,23); name[23]=0;
            int saved_pos=g_pos; tok_t saved_tok=g_tok;
            (void)saved_pos; (void)saved_tok;
            next_token();
            if(g_tok==TK_ASSIGN){
                next_token();
                boot_var_t *v=var_get_or_create(name);
                if(!v) return;
                { hval_t x; parse_expr(&x); if(!g_error) var_put(v,&x); }
                continue;
            }
            /* Not an assignment - treat as standalone expression (ignore result) */
            continue;
        }

        /* print expr */
        if(g_tok==TK_PRINT||g_tok==TK_PRINTLN){
            int nl=(g_tok==TK_PRINTLN); next_token();
            print_expr();
            if(nl && !g_error) h_puts("\n");
            continue;
        }

        /* input varname */
        if(g_tok==TK_INPUT){
            next_token(); if(g_tok==TK_LP) next_token();
            if(g_tok!=TK_IDENT){ boot_err("expected var name after input"); return; }
            char name[24]; strncpy(name,g_tok_str,23); name[23]=0; next_token();
            boot_var_t *v=var_get_or_create(name);
            if(!v) return;
            char ibuf[64]; boot_input_line(ibuf,64);
            /* try int first */
            int isnum=1;
            for(int i=0;ibuf[i];i++) if(!is_digit(ibuf[i])&&!(i==0&&ibuf[i]=='-')) isnum=0;
            if(isnum&&ibuf[0]){ v->is_str=0; v->ival=0; int neg=0; char *p=ibuf; if(*p=='-'){neg=1;p++;} while(*p) v->ival=v->ival*10+(*p++-'0'); if(neg)v->ival=-v->ival; }
            else { v->is_str=1; strncpy(v->sval,ibuf,BOOT_STRVAL-1); }
            continue;
        }

        /* clear */
        if(g_tok==TK_CLEAR){ next_token(); h_clear(); continue; }

        /* wait N  (milliseconds) */
        if(g_tok==TK_WAIT){ next_token(); int ms=parse_expr_int(); h_wait(ms); continue; }

        /* stop */
        if(g_tok==TK_STOP){ h_stop_now(); return; }   /* v0.9.19.5: also out of a loop */

        /* if cond then ... [else ...] end */
        if(g_tok==TK_IF){
            next_token();
            int cond=parse_cond();
            skip_nl();
            if(g_tok==TK_THEN) next_token();
            skip_nl();
            if(cond){
                parse_stmts(1); /* stop on else */
                if(g_tok==TK_ELSE){ next_token(); skip_block(0); }
                else if(g_tok==TK_END) next_token();
            } else {
                skip_block(1); /* skip to else or end */
                if(g_tok==TK_ELSE){ next_token(); skip_nl(); parse_stmts(0); if(g_tok==TK_END) next_token(); }
            }
            continue;
        }

        /* while cond do ... end */
        if(g_tok==TK_WHILE){
            int loop_pos=g_pos; int loop_line=g_line;
            next_token();
            int iter=0;
            while(!g_error){
                if(h_stopped()) return;
                int cond=parse_cond();
                skip_nl();
                if(g_tok==TK_DO) next_token();
                skip_nl();
                if(!cond){ skip_block(0); break; }
                parse_stmts(0);
                if(g_stopped) return;
                if(g_tok==TK_END) next_token();
                /* rewind to while */
                g_pos=loop_pos; g_line=loop_line;
                next_token();
                iter++;
                if(iter>10000 && !g_io_stop){      /* with a stop key there is no need */ boot_err("infinite loop guard"); break; }
            }
            continue;
        }

        /* rem comment - already handled in lexer as TK_NEWLINE */
        if(g_tok==TK_NEWLINE){ next_token(); continue; }

        /* readfile <path-expr> <var>
           Reads the contents of a file into a string variable.
           Example:  readfile "HOME/notes.txt" content
           Sets content="" if the file cannot be read. */
        if(g_tok==TK_READFILE){
            next_token();
            char path[64]; { hval_t x; parse_path(&x); strncpy(path,x.sval,63); path[63]=0; }
            /* next token must be variable name to store result */
            if(g_tok!=TK_IDENT){ boot_err("readfile: expected variable name"); continue; }
            boot_var_t *v=var_get_or_create(g_tok_str);
            next_token();
            if(!v) continue;
            static char rfbuf[BOOT_STRVAL];
            int rn = path[0] ? vfs_read(path, rfbuf, BOOT_STRVAL-1) : -1;
            v->is_str=1;
            if(rn>0){ rfbuf[rn]=0; strncpy(v->sval, rfbuf, BOOT_STRVAL-1); }
            else     { v->sval[0]=0; }
            continue;
        }

        /* writefile <path-expr> <value-expr>
           Writes a string value to a file (overwrites).
           Example:  writefile "HOME/log.txt" "hello world"
           Sets up a 0/1 success status in a future var if needed; for now
           it silently writes and continues. */
        if(g_tok==TK_WRITEFILE){
            next_token();
            char path[64]; { hval_t x; parse_path(&x); strncpy(path,x.sval,63); path[63]=0; }
            /* parse the value expression */
            hval_t result; parse_expr(&result); hv_to_str(&result);
            if(path[0]){
                const char *wdata = result.sval;
                vfs_write(path, wdata, (uint32_t)strlen(wdata));
            }
            continue;
        }

        /* exists <path-expr> <var>
           Sets var to 1 if file exists, 0 otherwise.
           Example:  exists "HOME/save.txt" found
                     if found == 1 then ... end */
        if(g_tok==TK_EXISTS){
            next_token();
            char path[64]; { hval_t x; parse_path(&x); strncpy(path,x.sval,63); path[63]=0; }
            if(g_tok!=TK_IDENT){ boot_err("exists: expected variable name"); continue; }
            boot_var_t *v=var_get_or_create(g_tok_str);
            next_token();
            if(!v) continue;
            v->is_str=0;
            v->ival = (path[0] && vfs_exists(path)) ? 1 : 0;
            continue;
        }

        /* unknown token - skip */
        next_token();
    }
}

/* ================================================================
   PUBLIC API
   ================================================================ */

/* One program at a time: the interpreter's state is these globals, and a
   program that waits for a key lets the other windows run. A task that is
   gone (its app crashed) holds nothing. */
extern int      task_current(void);
extern uint32_t task_id(int slot);
extern int      task_find_id(uint32_t id);
static uint32_t g_run_id; static int g_run_on;
int boot_busy(void){
    return g_run_on && g_run_id!=task_id(task_current()) && task_find_id(g_run_id)>=0;
}

static int run_source(const char *src);
extern int  hdef_open_ok(const char *path) __attribute__((weak));          /* v0.9.21.6, shell/defender.c */
extern void hdef_prog_begin(const char *path) __attribute__((weak)), hdef_prog_end(void) __attribute__((weak));
/* Run BOOT source from string, returns 1=ok, 0=error */
int boot_run_source(const char *src){
    if(boot_busy()){ vga_puts("H: another H program is running, end that one first\n"); return 0; }
    g_run_id=task_id(task_current()); g_run_on=1;
    /* v0.9.21.6: the ransomware shield, for Haven Code and the prompt too */
    if(hdef_prog_begin) hdef_prog_begin(0);
    int r=run_source(src);
    if(hdef_prog_end) hdef_prog_end();
    g_run_on=0;
    return r;
}
static int run_source(const char *src){
    /* init state */
    g_error=0; g_errmsg[0]=0; g_stopped=0; g_depth=0;
    g_var_count=0;
    g_line=1;

    int slen=0; while(src[slen]&&slen<BOOT_SRC_MAX-1) slen++;
    for(int i=0;i<slen;i++) g_src[i]=src[i];
    g_src[slen]=0;
    g_src_len=slen;
    g_pos=0;

    next_token();
    parse_stmts(0);

    if(g_error){
        h_puts("\nH error: "); h_puts(g_errmsg);
        h_puts(" (line "); char ln[8]; utoa((uint32_t)g_line,ln,10); h_puts(ln); h_puts(")\n");
        return 0;
    }
    return 1;
}

/* Run BOOT source from a FAT16 file, returns 1=ok, 0=error */
int boot_run_file(const char *path){
    static char fbuf[BOOT_SRC_MAX];
    if(hdef_open_ok && !hdef_open_ok(path)){ h_puts("H: HavenDefender did not open "); h_puts(path); h_puts("\n"); return 0; }
    int n=vfs_read(path,fbuf,BOOT_SRC_MAX-1);
    if(n<=0){
        h_puts("H: cannot open file: "); h_puts(path); h_puts("\n");
        return 0;
    }
    fbuf[n]=0;
    if(hdef_prog_begin) hdef_prog_begin(path);
    n=boot_run_source(fbuf);
    if(hdef_prog_end) hdef_prog_end();
    return n;
}

/* Interactive REPL */
void boot_repl(void){
    vga_set_color(VGA_LIGHT_CYAN,VGA_BLACK);
    vga_puts("H Language v0.2.0  (TechHaven Studios  --  HavenCode)\n");
    vga_puts("Type H code, blank line to run. Type: help  run  exit\n");
    vga_puts("Commands: run, clear, help, quit\n\n");
    vga_set_color(VGA_WHITE,VGA_BLACK);

    static char prog[BOOT_SRC_MAX];
    int prog_len=0;

    while(1){
        /* prompt */
        vga_set_color(VGA_LIGHT_GREEN,VGA_BLACK);
        vga_puts("boot> ");
        vga_set_color(VGA_WHITE,VGA_BLACK);

        /* read one line */
        char line[128]; int lp=0; line[0]=0;
        while(1){
            int c=keyboard_waitchar();
            if(c==27){ vga_puts("\n"); goto done; }
            if(c=='\n'||c=='\r'){ line[lp]=0; vga_puts("\n"); break; }
            if((c=='\b'||c==127)&&lp>0){ lp--; line[lp]=0; vga_puts("\b \b"); }
            else if(c>=32&&c<127&&lp<126){ line[lp++]=c; line[lp]=0; char ch[2]={c,0}; vga_puts(ch); }
        }

        /* special commands */
        if(strcmp(line,"quit")==0||strcmp(line,"exit")==0) goto done;
        if(strcmp(line,"help")==0){
            vga_set_color(VGA_LIGHT_CYAN,VGA_BLACK);
            vga_puts("H Language quick reference (H / H++ / H#):\n");
            vga_puts("  var x = 10         declare integer\n");
            vga_puts("  var s = \"hello\"    declare string\n");
            vga_puts("  print x + \" world\" print (no newline)\n");
            vga_puts("  println x          print with newline\n");
            vga_puts("  input x            read from keyboard\n");
            vga_puts("  x = x + 1         assignment\n");
            vga_puts("  if x > 5 then ... else ... end\n");
            vga_puts("  while x < 10 do ... end\n");
            vga_puts("  wait 500           wait milliseconds\n");
            vga_puts("  clear              clear screen\n");
            vga_puts("  stop               stop program\n");
            vga_puts("  abs x  len s  str(n)\n");
            vga_puts("  readfile \"path\" v  read file into variable\n");
            vga_puts("  writefile \"path\" v write variable to file\n");
            vga_puts("  exists \"path\" v   1 if file exists, else 0\n");
            vga_set_color(VGA_WHITE,VGA_BLACK);
            prog_len=0; prog[0]=0;
            continue;
        }
        if(strcmp(line,"clear")==0){ prog_len=0; prog[0]=0; vga_puts("(program cleared)\n"); continue; }
        if(strcmp(line,"run")==0||line[0]==0){
            if(prog_len>0){
                vga_set_color(VGA_DARK_GREY,VGA_BLACK);
                vga_puts("--- running ---\n");
                vga_set_color(VGA_WHITE,VGA_BLACK);
                boot_run_source(prog);
                vga_set_color(VGA_DARK_GREY,VGA_BLACK);
                vga_puts("--- done ---\n");
                vga_set_color(VGA_WHITE,VGA_BLACK);
                prog_len=0; prog[0]=0;
            }
            continue;
        }

        /* accumulate line into program buffer */
        int ll=(int)strlen(line);
        if(prog_len+ll+2<BOOT_SRC_MAX){
            for(int i=0;i<ll;i++) prog[prog_len++]=line[i];
            prog[prog_len++]='\n';
            prog[prog_len]=0;
        } else {
            vga_puts("(program buffer full - type run to execute)\n");
        }
    }
done:
    vga_set_color(VGA_WHITE,VGA_BLACK);
}
