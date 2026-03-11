/*
 * MicroCore Compiler (mcc) - v1.0
 * Translates .mc files to C++ via LLVM-compatible output
 * Supports 16-bit, 32-bit, 64-bit targets
 * Author: MicroCore Project
 *
 * Usage: ./mcc input.mc output.cpp [16|32|64]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>

/* ========== CONFIG ========== */
#define MAX_LINE     512
#define MAX_TOKENS   64
#define MAX_VARS     256
#define MAX_FUNCS    128
#define MAX_BODY     4096
#define VERSION      "1.0.0"

/* ========== TOKEN TYPES ========== */
typedef enum {
    TK_IDENT, TK_NUMBER, TK_STRING, TK_LPAREN, TK_RPAREN,
    TK_LBRACE, TK_RBRACE, TK_LBRACKET, TK_RBRACKET,
    TK_SEMICOLON, TK_COMMA, TK_COLON, TK_ARROW,
    TK_EQ, TK_NEQ, TK_LT, TK_GT, TK_LEQ, TK_GEQ,
    TK_PLUS, TK_MINUS, TK_MUL, TK_DIV, TK_MOD,
    TK_AND, TK_OR, TK_NOT, TK_BAND, TK_BOR, TK_BXOR,
    TK_ASSIGN, TK_PLUSEQ, TK_MINUSEQ,
    TK_KW_MODULE, TK_KW_ENTRY, TK_KW_FN, TK_KW_LET,
    TK_KW_MUT, TK_KW_IF, TK_KW_ELSE, TK_KW_LOOP,
    TK_KW_BREAK, TK_KW_RETURN, TK_KW_PORT, TK_KW_MEM,
    TK_KW_INLINE, TK_KW_EXTERN, TK_KW_ASM, TK_KW_STRUCT,
    TK_KW_ENUM, TK_KW_MATCH, TK_KW_TRUE, TK_KW_FALSE,
    TK_KW_NULL, TK_KW_WHILE, TK_KW_FOR, TK_KW_IMPORT,
    TK_EOF, TK_UNKNOWN
} TokenType;

typedef struct {
    TokenType type;
    char      value[MAX_LINE];
    int       line;
} Token;

/* ========== LEXER STATE ========== */
static char   src[1 << 20];   /* 1MB source buffer */
static int    src_pos  = 0;
static int    src_len  = 0;
static int    cur_line = 1;
static Token  tokens[1 << 16];
static int    tok_count = 0;
static int    tok_pos   = 0;

/* ========== OUTPUT BUFFER ========== */
static char   out[1 << 22];   /* 4MB output buffer */
static int    out_pos = 0;
static int    bit_mode = 64;

/* ========== HELPERS ========== */
static void emit(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    out_pos += vsprintf(out + out_pos, fmt, ap);
    va_end(ap);
}

static const char *bit_type(void) {
    if (bit_mode == 16) return "uint16_t";
    if (bit_mode == 32) return "uint32_t";
    return "uint64_t";
}

static const char *bit_ptr(void) {
    if (bit_mode == 16) return "uint16_t*";
    if (bit_mode == 32) return "uint32_t*";
    return "uint64_t*";
}

/* ========== KEYWORD TABLE ========== */
static struct { const char *kw; TokenType tk; } kw_table[] = {
    {"module",  TK_KW_MODULE},  {"entry",   TK_KW_ENTRY},
    {"fn",      TK_KW_FN},      {"let",     TK_KW_LET},
    {"mut",     TK_KW_MUT},     {"if",      TK_KW_IF},
    {"else",    TK_KW_ELSE},    {"loop",    TK_KW_LOOP},
    {"break",   TK_KW_BREAK},   {"return",  TK_KW_RETURN},
    {"port",    TK_KW_PORT},    {"mem",     TK_KW_MEM},
    {"inline",  TK_KW_INLINE},  {"extern",  TK_KW_EXTERN},
    {"asm",     TK_KW_ASM},     {"struct",  TK_KW_STRUCT},
    {"enum",    TK_KW_ENUM},    {"match",   TK_KW_MATCH},
    {"true",    TK_KW_TRUE},    {"false",   TK_KW_FALSE},
    {"null",    TK_KW_NULL},    {"while",   TK_KW_WHILE},
    {"for",     TK_KW_FOR},     {"import",  TK_KW_IMPORT},
    {NULL, TK_UNKNOWN}
};

static TokenType lookup_kw(const char *s) {
    for (int i = 0; kw_table[i].kw; i++)
        if (strcmp(s, kw_table[i].kw) == 0) return kw_table[i].tk;
    return TK_IDENT;
}

/* ========== LEXER ========== */
static char peek(void)   { return src_pos < src_len ? src[src_pos]   : 0; }
static char peek2(void)  { return src_pos+1 < src_len ? src[src_pos+1]: 0; }
static char advance(void){ char c = src[src_pos++]; if(c=='\n') cur_line++; return c; }

static void skip_ws(void) {
    while (src_pos < src_len) {
        char c = peek();
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { advance(); }
        else if (c == '/' && peek2() == '/') {
            while (src_pos < src_len && peek() != '\n') advance();
        } else if (c == '/' && peek2() == '*') {
            advance(); advance();
            while (src_pos < src_len) {
                if (peek() == '*' && peek2() == '/') { advance(); advance(); break; }
                advance();
            }
        } else break;
    }
}

static void add_token(TokenType t, const char *v) {
    tokens[tok_count].type = t;
    tokens[tok_count].line = cur_line;
    strncpy(tokens[tok_count].value, v, MAX_LINE-1);
    tok_count++;
}

static void tokenize(void) {
    while (src_pos < src_len) {
        skip_ws();
        if (src_pos >= src_len) break;
        char c = peek();
        int  ln = cur_line;

        /* Number */
        if (isdigit(c) || (c=='0' && (peek2()=='x'||peek2()=='b'))) {
            char buf[64]; int i=0;
            if (c=='0' && (peek2()=='x'||peek2()=='b')) { buf[i++]=advance(); buf[i++]=advance(); }
            while (isalnum(peek())) buf[i++]=advance();
            buf[i]=0; add_token(TK_NUMBER, buf); continue;
        }

        /* Identifier / keyword */
        if (isalpha(c) || c=='_') {
            char buf[MAX_LINE]; int i=0;
            while (isalnum(peek()) || peek()=='_') buf[i++]=advance();
            buf[i]=0;
            TokenType t = lookup_kw(buf);
            add_token(t, buf); continue;
        }

        /* String */
        if (c=='"') {
            char buf[MAX_LINE]; int i=0; advance();
            while (src_pos < src_len && peek()!='"') {
                if (peek()=='\\') { buf[i++]=advance(); }
                buf[i++]=advance();
            }
            if (peek()=='"') advance();
            buf[i]=0; add_token(TK_STRING, buf); continue;
        }

        /* Two-char operators */
        advance();
        char n = peek();
        if (c=='=' && n=='=') { advance(); add_token(TK_EQ,"=="); }
        else if(c=='!'&&n=='='){ advance(); add_token(TK_NEQ,"!="); }
        else if(c=='<'&&n=='='){ advance(); add_token(TK_LEQ,"<="); }
        else if(c=='>'&&n=='='){ advance(); add_token(TK_GEQ,">="); }
        else if(c=='+'&&n=='='){ advance(); add_token(TK_PLUSEQ,"+="); }
        else if(c=='-'&&n=='='){ advance(); add_token(TK_MINUSEQ,"-="); }
        else if(c=='-'&&n=='>'){ advance(); add_token(TK_ARROW,"->"); }
        else if(c=='&'&&n=='&'){ advance(); add_token(TK_AND,"&&"); }
        else if(c=='|'&&n=='|'){ advance(); add_token(TK_OR,"||"); }
        /* Single-char */
        else {
            char s[2]={c,0};
            TokenType t = TK_UNKNOWN;
            switch(c){
                case '(': t=TK_LPAREN;    break; case ')': t=TK_RPAREN;   break;
                case '{': t=TK_LBRACE;    break; case '}': t=TK_RBRACE;   break;
                case '[': t=TK_LBRACKET;  break; case ']': t=TK_RBRACKET; break;
                case ';': t=TK_SEMICOLON; break; case ',': t=TK_COMMA;    break;
                case ':': t=TK_COLON;     break; case '=': t=TK_ASSIGN;   break;
                case '<': t=TK_LT;        break; case '>': t=TK_GT;       break;
                case '+': t=TK_PLUS;      break; case '-': t=TK_MINUS;    break;
                case '*': t=TK_MUL;       break; case '/': t=TK_DIV;      break;
                case '%': t=TK_MOD;       break; case '!': t=TK_NOT;      break;
                case '&': t=TK_BAND;      break; case '|': t=TK_BOR;      break;
                case '^': t=TK_BXOR;      break;
                default: break;
            }
            add_token(t, s);
        }
    }
    add_token(TK_EOF, "");
}

/* ========== PARSER / CODE GEN ========== */
static Token *cur(void)  { return &tokens[tok_pos]; }
static Token *eat(void)  { return &tokens[tok_pos++]; }
static int   peek_tk(TokenType t) { return tokens[tok_pos].type == t; }

static void expect(TokenType t, const char *msg) {
    if (!peek_tk(t)) {
        fprintf(stderr, "MCC Error line %d: expected %s, got '%s'\n",
                cur()->line, msg, cur()->value);
        exit(1);
    }
    eat();
}

/* Forward decls */
static void parse_stmt(void);
static void parse_expr(void);
static void parse_block(void);

/* ---- Type mapping ---- */
static const char *map_type(const char *mc_type) {
    if (!strcmp(mc_type,"u8"))   return "uint8_t";
    if (!strcmp(mc_type,"u16"))  return "uint16_t";
    if (!strcmp(mc_type,"u32"))  return "uint32_t";
    if (!strcmp(mc_type,"u64"))  return "uint64_t";
    if (!strcmp(mc_type,"i8"))   return "int8_t";
    if (!strcmp(mc_type,"i16"))  return "int16_t";
    if (!strcmp(mc_type,"i32"))  return "int32_t";
    if (!strcmp(mc_type,"i64"))  return "int64_t";
    if (!strcmp(mc_type,"f32"))  return "float";
    if (!strcmp(mc_type,"f64"))  return "double";
    if (!strcmp(mc_type,"bool")) return "bool";
    if (!strcmp(mc_type,"void")) return "void";
    if (!strcmp(mc_type,"str"))  return "const char*";
    if (!strcmp(mc_type,"ptr"))  return bit_ptr();
    if (!strcmp(mc_type,"word")) return bit_type();
    if (!strcmp(mc_type,"byte")) return "uint8_t";
    return mc_type; /* user-defined */
}

/* ---- Parse a type (possibly ptr: u8*) ---- */
static void parse_type(char *out_type) {
    if (!peek_tk(TK_IDENT)) { strcpy(out_type,"auto"); return; }
    strcpy(out_type, map_type(eat()->value));
    while (peek_tk(TK_MUL)) { eat(); strcat(out_type,"*"); }
}

/* ---- Expression ---- */
static void parse_expr(void) {
    /* Unary */
    if (peek_tk(TK_NOT))   { emit("!"); eat(); parse_expr(); return; }
    if (peek_tk(TK_MINUS)) { emit("-"); eat(); parse_expr(); return; }
    if (peek_tk(TK_BAND))  { emit("&"); eat(); parse_expr(); return; }
    if (peek_tk(TK_MUL))   { emit("*"); eat(); parse_expr(); return; }

    /* Primary */
    if (peek_tk(TK_NUMBER))      { emit("%s", eat()->value); }
    else if (peek_tk(TK_STRING)) { emit("\"%s\"", eat()->value); }
    else if (peek_tk(TK_KW_TRUE))  { eat(); emit("true"); }
    else if (peek_tk(TK_KW_FALSE)) { eat(); emit("false"); }
    else if (peek_tk(TK_KW_NULL))  { eat(); emit("nullptr"); }
    else if (peek_tk(TK_KW_MEM)) {
        /* mem[addr] -> *((volatile TYPE*)addr) */
        eat();
        expect(TK_LBRACKET,"[");
        emit("*((volatile %s*)(", bit_type());
        parse_expr();
        emit("))");
        expect(TK_RBRACKET,"]");
    }
    else if (peek_tk(TK_KW_PORT)) {
        /* port[N] -> __builtin_inb(N)  (x86) */
        eat();
        expect(TK_LBRACKET,"[");
        emit("__builtin_ia32_inb(");
        parse_expr();
        emit(")");
        expect(TK_RBRACKET,"]");
    }
    else if (peek_tk(TK_LPAREN)) {
        eat(); emit("("); parse_expr(); emit(")");
        expect(TK_RPAREN,")");
    }
    else if (peek_tk(TK_IDENT)) {
        char name[MAX_LINE]; strcpy(name, eat()->value);
        /* Function call? */
        if (peek_tk(TK_LPAREN)) {
            eat(); emit("%s(", name);
            if (!peek_tk(TK_RPAREN)) {
                parse_expr();
                while (peek_tk(TK_COMMA)) { eat(); emit(","); parse_expr(); }
            }
            eat(); emit(")");
        }
        /* Array index? */
        else if (peek_tk(TK_LBRACKET)) {
            eat(); emit("%s[", name); parse_expr();
            expect(TK_RBRACKET,"]"); emit("]");
        }
        else { emit("%s", name); }
    }

    /* Binary operators (left-assoc, simple) */
    again:
    if (peek_tk(TK_PLUS))   { eat(); emit("+"); parse_expr(); }
    else if(peek_tk(TK_MINUS))  { eat(); emit("-"); parse_expr(); }
    else if(peek_tk(TK_MUL))    { eat(); emit("*"); parse_expr(); }
    else if(peek_tk(TK_DIV))    { eat(); emit("/"); parse_expr(); }
    else if(peek_tk(TK_MOD))    { eat(); emit("%%"); parse_expr(); }
    else if(peek_tk(TK_EQ))     { eat(); emit("=="); parse_expr(); }
    else if(peek_tk(TK_NEQ))    { eat(); emit("!="); parse_expr(); }
    else if(peek_tk(TK_LT))     { eat(); emit("<"); parse_expr(); }
    else if(peek_tk(TK_GT))     { eat(); emit(">"); parse_expr(); }
    else if(peek_tk(TK_LEQ))    { eat(); emit("<="); parse_expr(); }
    else if(peek_tk(TK_GEQ))    { eat(); emit(">="); parse_expr(); }
    else if(peek_tk(TK_AND))    { eat(); emit("&&"); parse_expr(); }
    else if(peek_tk(TK_OR))     { eat(); emit("||"); parse_expr(); }
    else if(peek_tk(TK_BAND))   { eat(); emit("&"); parse_expr(); }
    else if(peek_tk(TK_BOR))    { eat(); emit("|"); parse_expr(); }
    else if(peek_tk(TK_BXOR))   { eat(); emit("^"); parse_expr(); }
}

/* ---- Block ---- */
static void parse_block(void) {
    expect(TK_LBRACE,"{");
    emit("{\n");
    while (!peek_tk(TK_RBRACE) && !peek_tk(TK_EOF)) parse_stmt();
    expect(TK_RBRACE,"}");
    emit("}\n");
}

/* ---- Statement ---- */
static void parse_stmt(void) {
    /* let / mut */
    if (peek_tk(TK_KW_LET) || peek_tk(TK_KW_MUT)) {
        int is_mut = peek_tk(TK_KW_MUT);
        eat();
        char vname[MAX_LINE]; strcpy(vname, eat()->value);
        char vtype[MAX_LINE] = "auto";
        if (peek_tk(TK_COLON)) { eat(); parse_type(vtype); }
        
        emit("%s %s", vtype, vname);
        if (peek_tk(TK_ASSIGN)) { eat(); emit(" = "); parse_expr(); }
        emit(";\n");
        expect(TK_SEMICOLON,";"); return;
    }

    /* return */
    if (peek_tk(TK_KW_RETURN)) {
        eat(); emit("return ");
        if (!peek_tk(TK_SEMICOLON)) parse_expr();
        emit(";\n"); expect(TK_SEMICOLON,";"); return;
    }

    /* break */
    if (peek_tk(TK_KW_BREAK)) {
        eat(); emit("break;\n"); expect(TK_SEMICOLON,";"); return;
    }

    /* if / else */
    if (peek_tk(TK_KW_IF)) {
        eat();
        expect(TK_LPAREN,"("); emit("if("); parse_expr(); emit(")");
        expect(TK_RPAREN,")");
        parse_block();
        if (peek_tk(TK_KW_ELSE)) { eat(); emit("else "); parse_block(); }
        return;
    }

    /* while */
    if (peek_tk(TK_KW_WHILE)) {
        eat();
        expect(TK_LPAREN,"("); emit("while("); parse_expr(); emit(")");
        expect(TK_RPAREN,")");
        parse_block(); return;
    }

    /* loop -> while(true) */
    if (peek_tk(TK_KW_LOOP)) {
        eat(); emit("while(true)"); parse_block(); return;
    }

    /* for */
    if (peek_tk(TK_KW_FOR)) {
        eat();
        expect(TK_LPAREN,"(");
        emit("for(");
        /* init */
        if (!peek_tk(TK_SEMICOLON)) parse_expr();
        expect(TK_SEMICOLON,";"); emit(";");
        /* cond */
        if (!peek_tk(TK_SEMICOLON)) parse_expr();
        expect(TK_SEMICOLON,";"); emit(";");
        /* step */
        if (!peek_tk(TK_RPAREN)) parse_expr();
        expect(TK_RPAREN,")"); emit(")");
        parse_block(); return;
    }

    /* asm { "..." } */
    if (peek_tk(TK_KW_ASM)) {
        eat(); expect(TK_LBRACE,"{");
        emit("__asm__ volatile(");
        while (!peek_tk(TK_RBRACE) && !peek_tk(TK_EOF)) {
            if (peek_tk(TK_STRING)) emit("\"%s\"", eat()->value);
            else eat();
        }
        expect(TK_RBRACE,"}");
        emit(");\n"); return;
    }

    /* match (expr) { val => block, ... } */
    if (peek_tk(TK_KW_MATCH)) {
        eat();
        expect(TK_LPAREN,"("); emit("switch("); parse_expr(); emit("){\n");
        expect(TK_RPAREN,")");
        expect(TK_LBRACE,"{");
        while (!peek_tk(TK_RBRACE) && !peek_tk(TK_EOF)) {
            if (peek_tk(TK_IDENT) && strcmp(cur()->value,"_")==0) {
                eat(); emit("default:\n");
            } else {
                emit("case "); parse_expr(); emit(":\n");
            }
            expect(TK_ARROW,"=>");
            parse_block();
            emit("break;\n");
            if (peek_tk(TK_COMMA)) eat();
        }
        expect(TK_RBRACE,"}");
        emit("}\n"); return;
    }

    /* struct def */
    if (peek_tk(TK_KW_STRUCT)) {
        eat();
        char sname[MAX_LINE]; strcpy(sname, eat()->value);
        emit("struct %s ", sname);
        expect(TK_LBRACE,"{");
        emit("{\n");
        while (!peek_tk(TK_RBRACE) && !peek_tk(TK_EOF)) {
            char fname[MAX_LINE]; strcpy(fname, eat()->value);
            char ftype[MAX_LINE]; expect(TK_COLON,":"); parse_type(ftype);
            emit("  %s %s;\n", ftype, fname);
            if (peek_tk(TK_COMMA)) eat();
        }
        expect(TK_RBRACE,"}");
        emit("};\n"); return;
    }

    /* enum */
    if (peek_tk(TK_KW_ENUM)) {
        eat();
        char ename[MAX_LINE]; strcpy(ename, eat()->value);
        emit("enum class %s : %s ", ename, bit_type());
        expect(TK_LBRACE,"{");
        emit("{\n");
        while (!peek_tk(TK_RBRACE) && !peek_tk(TK_EOF)) {
            emit("  %s", eat()->value);
            if (peek_tk(TK_ASSIGN)) { eat(); emit("="); parse_expr(); }
            if (peek_tk(TK_COMMA)) { eat(); emit(",\n"); } else emit("\n");
        }
        expect(TK_RBRACE,"}");
        emit("};\n"); return;
    }

    /* port[N] = expr  (outb) */
    if (peek_tk(TK_KW_PORT)) {
        eat();
        expect(TK_LBRACKET,"["); emit("__builtin_ia32_outb("); parse_expr();
        expect(TK_RBRACKET,"]");
        expect(TK_ASSIGN,"="); emit(","); parse_expr(); emit(");\n");
        expect(TK_SEMICOLON,";"); return;
    }

    /* mem[addr] = expr */
    if (peek_tk(TK_KW_MEM)) {
        eat();
        expect(TK_LBRACKET,"[");
        emit("*((volatile %s*)(", bit_type()); parse_expr(); emit(")) = ");
        expect(TK_RBRACKET,"]");
        expect(TK_ASSIGN,"=");
        parse_expr(); emit(";\n");
        expect(TK_SEMICOLON,";"); return;
    }

    /* Block */
    if (peek_tk(TK_LBRACE)) { parse_block(); return; }

    /* Generic expr statement (call, assign) */
    if (peek_tk(TK_IDENT)) {
        char name[MAX_LINE]; strcpy(name, eat()->value);

        /* Assignment */
        if (peek_tk(TK_ASSIGN)) {
            eat(); emit("%s = ", name); parse_expr(); emit(";\n");
            expect(TK_SEMICOLON,";"); return;
        }
        if (peek_tk(TK_PLUSEQ)) {
            eat(); emit("%s += ", name); parse_expr(); emit(";\n");
            expect(TK_SEMICOLON,";"); return;
        }
        if (peek_tk(TK_MINUSEQ)) {
            eat(); emit("%s -= ", name); parse_expr(); emit(";\n");
            expect(TK_SEMICOLON,";"); return;
        }
        /* Array assign */
        if (peek_tk(TK_LBRACKET)) {
            eat(); emit("%s[", name); parse_expr();
            expect(TK_RBRACKET,"]");
            expect(TK_ASSIGN,"="); emit("] = "); parse_expr(); emit(";\n");
            expect(TK_SEMICOLON,";"); return;
        }
        /* Function call */
        if (peek_tk(TK_LPAREN)) {
            eat(); emit("%s(", name);
            if (!peek_tk(TK_RPAREN)) {
                parse_expr();
                while (peek_tk(TK_COMMA)) { eat(); emit(","); parse_expr(); }
            }
            eat(); emit(");\n");
            expect(TK_SEMICOLON,";"); return;
        }
        /* Member access */
        if (peek_tk(TK_COLON)) {
            eat(); char mem2[MAX_LINE]; strcpy(mem2, eat()->value);
            if (peek_tk(TK_ASSIGN)) {
                eat(); emit("%s.%s = ", name, mem2); parse_expr(); emit(";\n");
                expect(TK_SEMICOLON,";"); return;
            }
        }
    }

    /* skip unknown token */
    fprintf(stderr,"MCC Warning line %d: unexpected token '%s'\n",
            cur()->line, cur()->value);
    eat();
}

/* ---- Function ---- */
static void parse_fn(int is_extern, int is_inline) {
    expect(TK_KW_FN,"fn");
    char fname[MAX_LINE]; strcpy(fname, eat()->value);

    if (is_inline) emit("__attribute__((always_inline)) inline ");
    if (is_extern) emit("extern \"C\" ");

    /* params */
    expect(TK_LPAREN,"(");
    char ret_type[MAX_LINE] = "void";

    /* return type before params: fn name -> type ( */
    /* Actually: fn name(params) -> type */
    /* Build param list */
    char params[MAX_LINE*4] = "";
    while (!peek_tk(TK_RPAREN) && !peek_tk(TK_EOF)) {
        char pname[MAX_LINE]; strcpy(pname, eat()->value);
        char ptype[MAX_LINE]; expect(TK_COLON,":"); parse_type(ptype);
        strcat(params, ptype); strcat(params, " "); strcat(params, pname);
        if (peek_tk(TK_COMMA)) { eat(); strcat(params,","); }
    }
    expect(TK_RPAREN,")");

    if (peek_tk(TK_ARROW)) { eat(); parse_type(ret_type); }

    emit("%s %s(%s)", ret_type, fname, params);

    if (is_extern || peek_tk(TK_SEMICOLON)) { eat(); emit(";\n"); }
    else { parse_block(); }
}

/* ---- Top level ---- */
static void parse_top(void) {
    while (!peek_tk(TK_EOF)) {
        /* module NAME { ... } -> namespace */
        if (peek_tk(TK_KW_MODULE)) {
            eat();
            char mname[MAX_LINE]; strcpy(mname, eat()->value);
            emit("namespace %s ", mname);
            expect(TK_LBRACE,"{");
            emit("{\n");
            while (!peek_tk(TK_RBRACE) && !peek_tk(TK_EOF)) parse_top();
            expect(TK_RBRACE,"}");
            emit("} // namespace %s\n", mname);
            continue;
        }

        /* import "file" */
        if (peek_tk(TK_KW_IMPORT)) {
            eat();
            char inc[MAX_LINE]; strcpy(inc, eat()->value);
            emit("#include \"%s\"\n", inc);
            expect(TK_SEMICOLON,";"); continue;
        }

        /* entry -> int main() or kernel_main */
        if (peek_tk(TK_KW_ENTRY)) {
            eat();
            char ename[MAX_LINE] = "kernel_main";
            if (peek_tk(TK_IDENT)) strcpy(ename, eat()->value);
            emit("extern \"C\" void %s()", ename);
            parse_block(); continue;
        }

        int is_extern = 0, is_inline = 0;
        if (peek_tk(TK_KW_EXTERN)) { eat(); is_extern=1; }
        if (peek_tk(TK_KW_INLINE)) { eat(); is_inline=1; }

        if (peek_tk(TK_KW_FN))     { parse_fn(is_extern, is_inline); continue; }
        if (peek_tk(TK_KW_STRUCT)) { parse_stmt(); continue; }
        if (peek_tk(TK_KW_ENUM))   { parse_stmt(); continue; }

        /* global let/mut */
        if (peek_tk(TK_KW_LET) || peek_tk(TK_KW_MUT)) { parse_stmt(); continue; }

        /* skip */
        fprintf(stderr,"MCC Warning line %d: unexpected top-level token '%s'\n",
                cur()->line, cur()->value);
        eat();
    }
}

/* ========== EMIT HEADER ========== */
static void emit_header(const char *input_file) {
    emit("/* AUTO-GENERATED by MicroCore Compiler v%s */\n", VERSION);
    emit("/* Source: %s | Bits: %d */\n\n", input_file, bit_mode);
    emit("#pragma once\n");
    emit("#include <stdint.h>\n");
    emit("#include <stddef.h>\n");
    emit("#include <stdbool.h>\n");
    if (bit_mode == 64) emit("#define MCARCH 64\n");
    if (bit_mode == 32) emit("#define MCARCH 32\n");
    if (bit_mode == 16) emit("#define MCARCH 16\n");
    emit("#define MC_WORD_BITS %d\n\n", bit_mode);
    emit("/* MicroCore builtins */\n");
    emit("static inline void mc_hlt() { __asm__ volatile(\"hlt\"); }\n");
    emit("static inline void mc_cli() { __asm__ volatile(\"cli\"); }\n");
    emit("static inline void mc_sti() { __asm__ volatile(\"sti\"); }\n");
    emit("static inline void mc_nop() { __asm__ volatile(\"nop\"); }\n");
    emit("static inline uint8_t  mc_inb(uint16_t p){uint8_t v;__asm__ volatile(\"inb %%dx,%%al\":\"=a\"(v):\"d\"(p));return v;}\n");
    emit("static inline void     mc_outb(uint16_t p,uint8_t v){__asm__ volatile(\"outb %%al,%%dx\"::\"a\"(v),\"d\"(p));}\n");
    emit("static inline uint16_t mc_inw(uint16_t p){uint16_t v;__asm__ volatile(\"inw %%dx,%%ax\":\"=a\"(v):\"d\"(p));return v;}\n");
    emit("static inline void     mc_outw(uint16_t p,uint16_t v){__asm__ volatile(\"outw %%ax,%%dx\"::\"a\"(v),\"d\"(p));}\n");
    emit("template<typename T> static inline T mc_read(uintptr_t a){return *((volatile T*)a);}\n");
    emit("template<typename T> static inline void mc_write(uintptr_t a,T v){*((volatile T*)a)=v;}\n");
    emit("\n");
}

/* ========== MAIN ========== */
int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr,
            "MicroCore Compiler v%s\n"
            "Usage: mcc <input.mc> <output.cpp> [16|32|64]\n"
            "Example: ./mcc kernel.mc kernel.cpp 64\n",
            VERSION);
        return 1;
    }

    const char *in_file  = argv[1];
    const char *out_file = argv[2];

    if (argc >= 4) {
        bit_mode = atoi(argv[3]);
        if (bit_mode != 16 && bit_mode != 32 && bit_mode != 64) {
            fprintf(stderr,"MCC: bit mode must be 16, 32, or 64\n");
            return 1;
        }
    }

    /* Read source */
    FILE *f = fopen(in_file,"rb");
    if (!f) { perror(in_file); return 1; }
    src_len = (int)fread(src, 1, sizeof(src)-1, f);
    fclose(f);
    src[src_len] = 0;

    /* Compile */
    tokenize();
    emit_header(in_file);
    parse_top();

    /* Write output */
    FILE *o = fopen(out_file,"wb");
    if (!o) { perror(out_file); return 1; }
    fwrite(out, 1, out_pos, o);
    fclose(o);

    printf("MCC: compiled '%s' -> '%s' [%d-bit, %d tokens, %d bytes output]\n",
           in_file, out_file, bit_mode, tok_count, out_pos);
    return 0;
}
