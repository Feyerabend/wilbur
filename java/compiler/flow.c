/* What Java insists on knowing before a program runs: that every statement can be reached, that
 * every variable has a value when it is read, and where every checked exception ends up. */
#include "jc.h"
#include <string.h>

typedef struct Set { uint64_t w[8]; } Set;                /* the variables that surely have a value */
typedef struct Fr {
    struct Fr *up; Node *n;                               /* a loop, switch or label; or a try */
    int fin, done;                                        /* fin: jumps out run a finally; done: which can end */
    Set brk, cont, gain; int nb, nc;
} Fr;
static Class *C; static Method *M; static Set S; static int alive; static Fr *top;
static const Set ALL = {{~0ull, ~0ull, ~0ull, ~0ull, ~0ull, ~0ull, ~0ull, ~0ull}};
#define ERR(pos, ...) error(C->unit, pos, __VA_ARGS__)

static Set meet(Set a, Set b) { for (int i = 0; i < 8; i++) a.w[i] &= b.w[i]; return a; }
static Set join(Set a, Set b) { for (int i = 0; i < 8; i++) a.w[i] |= b.w[i]; return a; }
static void give(Var *v) { S.w[v->idx >> 6] |= 1ull << (v->idx & 63); }
static void take(Var *v) { S.w[v->idx >> 6] &= ~(1ull << (v->idx & 63)); }
static int has(Var *v) { return S.w[v->idx >> 6] >> (v->idx & 63) & 1; }
static void stop(void) { alive = 0; S = ALL; }

static void raise(Class *e, int pos) {
    for (Fr *f = top; f; f = f->up) {
        if (f->fin) { if (!f->done) return; continue; }   /* swallowed */
        if (f->n->op != N_TRY) continue;
        for (Node *c = f->n->b; c; c = c->next) {
            Class *k = c->a->t->c;
            if (subclass(e, k)) { c->flag |= 8; return; }
            if (subclass(k, e)) c->flag |= 8;
        }
    }
    if (!is_checked(e)) return;
    if (!M) { ERR(pos, "Exception %s can't be thrown in an initializer.", dotted(e->name)); return; }
    for (int i = 0; i < M->nex; i++) if (subclass(e, M->ex[i])) return;
    ERR(pos, "Exception %s must be caught, or it must be declared in the throws clause of this method.", dotted(e->name));
}
static void raises(Method *m, int pos) { for (int i = 0; i < m->nex; i++) raise(m->ex[i], pos); }

static void cond(Node *, Set *, Set *);
static void ex(Node *n) {
    Set t, f;
    if (!n) return;
    switch (n->op) {
    case N_LOCAL: if (!has(n->var)) { ERR(n->pos, "Variable %s may not have been initialized.", n->var->name); give(n->var); } break;
    case N_FIELD: case N_ARRLEN: case N_INC: case N_INSTOF: ex(n->a); break;
    case N_CAST: ex(n->b); break;
    case N_INDEX: case N_OPASSIGN: ex(n->a); ex(n->b); break;
    case N_ASSIGN:
        if (n->a->op == N_LOCAL) { ex(n->b); give(n->a->var); }
        else { ex(n->a->a); if (n->a->op == N_INDEX) ex(n->a->b); ex(n->b); }
        break;
    case N_CALL: case N_NEW:
        if (n->op == N_CALL) ex(n->a);
        for (Node *a = n->b; a; a = a->next) ex(a);
        if (n->op == N_NEW || n->cls) raises(n->m, n->pos);
        break;
    case N_NEWARR: for (Node *a = n->b; a; a = a->next) ex(a); break;
    case N_ARRINIT: for (Node *a = n->a; a; a = a->next) ex(a); break;
    case N_UN: case N_BIN:
        if (n->o == O_NOT || n->o == O_LAND || n->o == O_LOR) { cond(n, &t, &f); S = meet(t, f); }
        else { ex(n->a); if (n->op == N_BIN) ex(n->b); }
        break;
    case N_COND: cond(n->a, &t, &f); S = t; ex(n->b); t = S; S = f; ex(n->c); S = meet(S, t); break;
    }
}
static void cond(Node *n, Set *t, Set *f) {               /* what is known if it is true, and if it is false */
    Set a, b, c, d;
    if (n->op == N_LIT) { *t = n->i ? S : ALL; *f = n->i ? ALL : S; return; }
    if (n->op == N_UN && n->o == O_NOT) { cond(n->a, f, t); return; }
    if (n->op == N_BIN && n->o == O_LAND) { cond(n->a, &a, &b); S = a; cond(n->b, t, &c); *f = meet(b, c); return; }
    if (n->op == N_BIN && n->o == O_LOR) { cond(n->a, &a, &b); S = b; cond(n->b, &c, f); *t = meet(a, c); return; }
    if (n->op == N_COND) {
        cond(n->a, &a, &b); S = a; cond(n->b, &a, &c); S = b; cond(n->c, &b, &d);
        *t = meet(a, b); *f = meet(c, d); return;
    }
    ex(n); *t = *f = S;
}
static int is_const(Node *n, int v) { return n->op == N_LIT && n->i == v; }

static void st(Node *);
static void list(Node *n) { for (; n; n = n->next) st(n); }
static Fr *push(Fr *f, Node *n) { memset(f, 0, sizeof *f); f->n = n; f->brk = f->cont = ALL; f->up = top; return top = f; }
static void after(Fr *f) { if (f->nb) { S = alive ? meet(S, f->brk) : f->brk; alive = 1; } }
static void again(Fr *f) { if (f->nc) { S = alive ? meet(S, f->cont) : f->cont; alive = 1; } }
static void merge(Set s, int live) { if (live) { S = alive ? meet(S, s) : s; alive = 1; } }

static void st(Node *n) {
    Set t, f, in; Fr fr;
    if (!n) return;
    if (!alive && n->op != N_EMPTY) { ERR(n->pos, "Statement not reached."); alive = 1; }
    switch (n->op) {
    case N_BLOCK: list(n->a); break;
    case N_VAR: take(n->var); if (n->b) { ex(n->b); give(n->var); } break;
    case N_EXPR: ex(n->a); break;
    case N_IF: {
        cond(n->a, &t, &f); S = t; st(n->b);
        int l = alive; t = S; S = f; alive = 1; st(n->c); merge(t, l);
        break;
    }
    case N_WHILE: case N_FOR: {
        Node *c = n->op == N_FOR ? n->b : n->a, *body = n->op == N_FOR ? n->d : n->b; int ever = !c || is_const(c, 1);
        if (n->op == N_FOR) list(n->a);
        if (c) cond(c, &t, &f); else t = S, f = ALL;
        push(&fr, n);
        if (c && is_const(c, 0)) { ERR(body->pos, "Statement not reached."); t = f; }
        S = t; st(body); again(&fr);
        if (n->op == N_FOR && alive) list(n->c);
        top = fr.up; alive = !ever; S = f; after(&fr);
        if (!alive) stop();
        break;
    }
    case N_DO:
        push(&fr, n); st(n->b); again(&fr); top = fr.up;
        if (alive) { cond(n->a, &t, &f); S = f; alive = !is_const(n->a, 1); }
        after(&fr); if (!alive) stop();
        break;
    case N_SWITCH: {
        int dflt = 0;
        ex(n->a); in = S; push(&fr, n);
        alive = 0;
        for (Node *c = n->b; c; c = c->next) { if (!c->a) dflt = 1; merge(in, 1); list(c->b); }
        if (!dflt || !n->b) merge(in, 1);
        top = fr.up; after(&fr); if (!alive) stop();
        break;
    }
    case N_LABEL: push(&fr, n); st(n->a); top = fr.up; after(&fr); break;
    case N_BREAK: case N_CONT: {
        Set s = S;
        for (Fr *x = top; x; x = x->up) {
            if (x->fin) { if (!x->done) break; s = join(s, x->gain); }
            else if (x->n == n->a) {
                if (n->op == N_BREAK) { x->brk = meet(x->brk, s); x->nb = 1; } else { x->cont = meet(x->cont, s); x->nc = 1; }
                break;
            }
        }
        stop(); break;
    }
    case N_RETURN: ex(n->a); stop(); break;
    case N_THROW: ex(n->a); if (n->a->t->k == T_CLASS) raise(n->a->t->c, n->pos); stop(); break;
    case N_SYNC: ex(n->a); st(n->b); break;
    case N_CTOR: for (Node *a = n->b; a; a = a->next) ex(a); if (n->m) raises(n->m, n->pos); break;
    case N_TRY: {
        Fr fin; int any;
        in = S; push(&fin, n); fin.fin = 1; top = fin.up;
        if (n->c) {                                       /* first of all, since it has the last word */
            st(n->c); fin.done = alive; fin.gain = S;
            if (!alive) n->flag |= 4;
            alive = 1; S = in; top = &fin;
        }
        push(&fr, n); st(n->a); top = fr.up;
        any = alive; t = S;
        for (Node *c = n->b; c; c = c->next) {
            Class *k = c->a->t->c; int late = 0;
            for (Node *d = n->b; d != c; d = d->next) late |= subclass(k, d->a->t->c);
            if (late) ERR(c->pos, "catch not reached.");
            else if (!(c->flag & 8) && is_checked(k) && k != get_class("java/lang/Exception") && k != get_class("java/lang/Throwable"))
                ERR(c->pos, "Exception %s is never thrown in the body of the corresponding try statement.", dotted(k->name));
            S = in; alive = 1; give(c->a->var); st(c->b);
            if (alive) { t = any ? meet(t, S) : S; any = 1; }
        }
        top = fin.up; S = t; alive = any;
        if (n->c) { S = join(S, fin.gain); alive &= fin.done; }
        if (!alive) stop();
        break;
    }
    }
}
void flow_method(Class *c, Method *m) {
    C = c; M = m; memset(&S, 0, sizeof S); alive = 1; top = NULL;
    for (Node *p = m->params; p; p = p->next) give(p->var);
    list(m->body->a);
    if (alive && m->ret != &t_void) ERR(m->end, "Return required at end of method.");
}
void flow_inits(Class *c) {
    C = c; M = NULL; top = NULL;
    for (Node *n = c->inits; n; n = n->next) {
        memset(&S, 0, sizeof S); alive = 1; st(n);
        if (!alive) ERR(n->pos, "A static block must be able to end.");
    }
}
