/* wjavac: a compiler for Java 1.0, the language of 1996, written in C.
 *
 *   parse.c  characters -> words -> a tree
 *   check.c  names, types and constants; reads compiled classes
 *   flow.c   what can be reached, which variables have a value, which exceptions get out
 *   gen.c    the tree -> class files (format 45.3), and main()
 *
 * Inner classes, class literals, new int[] {...}, final variables and later things are
 * recognised only to say when they came.
 */
#include <stddef.h>
#include <stdint.h>

typedef struct Type Type; typedef struct Class Class; typedef struct Node Node;
typedef struct Var Var; typedef struct Field Field; typedef struct Method Method; typedef struct Unit Unit;

enum { T_VOID, T_BOOL, T_BYTE, T_CHAR, T_SHORT, T_INT, T_LONG, T_FLOAT, T_DOUBLE, T_NULL, T_CLASS, T_ARRAY, T_ERR };
struct Type { int k; Class *c; Type *elem, *arr; };

enum { A_PUBLIC = 1, A_PRIVATE = 2, A_PROTECTED = 4, A_STATIC = 8, A_FINAL = 16, A_SYNC = 32, A_VOLATILE = 64,
       A_TRANSIENT = 128, A_NATIVE = 256, A_INTERFACE = 512, A_ABSTRACT = 1024 };

enum {  /* expressions as parsed */
    N_LIT = 1, N_NAME, N_DOT, N_INDEX, N_CALL, N_NEW, N_NEWARR, N_ARRINIT, N_UN, N_INC, N_BIN, N_ASSIGN, N_OPASSIGN,
    N_COND, N_INSTOF, N_CAST, N_THIS, N_SUPER, N_TYPEREF,
    /* after checking */
    N_LOCAL, N_FIELD, N_ARRLEN, N_TYPE, N_PKG, N_ERR,
    /* statements */
    N_BLOCK, N_VAR, N_EXPR, N_IF, N_WHILE, N_DO, N_FOR, N_SWITCH, N_CASE, N_LABEL, N_BREAK, N_CONT, N_RETURN,
    N_THROW, N_SYNC, N_TRY, N_CATCH, N_EMPTY, N_CTOR };
enum { O_ADD = 1, O_SUB, O_MUL, O_DIV, O_REM, O_SHL, O_SHR, O_USHR, O_AND, O_OR, O_XOR,
       O_LT, O_GT, O_LE, O_GE, O_EQ, O_NE, O_LAND, O_LOR, O_NOT, O_COM, O_NEG, O_POS };

/* N_BIN etc: o is the operator. N_INC: i is +1 or -1, dims 1 if the old value is the result.
   N_FOR: init a, condition b, step c, body d. N_TRY: body a, catches b, finally c. */
struct Node {
    int op, pos, o, dims, con;       /* con: the value is known now, in i, f or s */
    int flag;
    Node *a, *b, *c, *d, *next;
    char *s; int64_t i; double f;
    Type *t; Var *var; Field *fld; Method *m; Class *cls;
};
struct Var { char *name; Type *t; int idx, slot; Var *up; };
struct Field { Field *next; Class *cls; char *name; int flags, pos, busy; Type *t; Node *type, *init; };
struct Method {
    Method *next; Class *cls; char *name; int flags, pos, end, np, nvars, ctor;
    Type **p, *ret; Class **ex; int nex;
    Node *type, *params, *throws_, *body;
    Method *calls;                   /* this(...) */
};
struct Class {
    char *name; Class *hnext, *wnext;
    int state, hdr, mem, flags, pos, cyclic;
    Class *super, **ifs; int nif;
    Field *fields; Method *methods;
    Unit *unit; Node *supern, *ifn, *inits;      /* inits: N_EXPR assignments and static blocks, in order */
    Type *type;
};
struct Unit { char *file; char *src; size_t nsrc; uint16_t *ch; uint32_t *off; int n; char *pkg; Node *imports, *stars; };

/* parse.c */
void *alloc(size_t);
char *intern(const char *, size_t);
char *fmt(const char *, ...) __attribute__((format(printf, 1, 2)));
void error(Unit *, int pos, const char *, ...) __attribute__((format(printf, 3, 4)));
extern int nerrors;
Node *mk(int op, int pos);
Unit *parse(const char *file);
int line_of(Unit *, int pos);
extern Type t_void, t_bool, t_byte, t_char, t_short, t_int, t_long, t_float, t_double, t_null, t_err;

/* check.c */
extern Class *worklist, *c_object, *c_string;
extern int no_lib;
extern const char *class_dir;
Class *get_class(const char *);
int load(Class *);                   /* 0: there is no such class */
void declare(Unit *, Class *);
void members(Class *);
void check_class(Class *);
int subclass(Class *, Class *);
Type *class_type(Class *), *array_of(Type *);
char *desc(Type *), *method_desc(Method *), *show(Type *), *dotted(const char *);
Method *find_method(Class *, const char *name, const char *desc);
int is_checked(Class *);
char *read_all(const char *, size_t *);

/* flow.c */
void flow_method(Class *, Method *);
void flow_inits(Class *);

/* gen.c */
uint8_t *generate(Class *, size_t *, int lines);
