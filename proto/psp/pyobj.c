/* PSPURP Ren'Py player: Python objects for path A (docs/PYTHON.md, "Classes and objects"). MIT.
 * #included by vn.c before eval(). Lists (2), dicts (3, key/value pairs), instances of game classes (5, attribute
 * name/value pairs) and class attribute holders (6) live in one heap of handles; values are (word, type) pairs as
 * everywhere in the VM: 0 int, 1 string id, 2 list, 3 dict, 4 float bits, 5 instance, 6 class (word = class index).
 * Variables hold references (Python semantics; format-3 scripts keep copy-on-assign). Mark-and-sweep GC: roots are the
 * variables, the call frames, every running eval() stack, class attributes and a few C temporaries.
 * Game functions and methods are subroutines (OP_PRET ends one) run by a nested run() with their own locals frame. */

enum { E_LOC = 25, E_GETATTR, E_SETATTR, E_NEW, E_CALL, E_MCALL, E_ISINST, E_HASATTR, E_SLICE, E_CLASS, E_TYPEIS,
       E_LISTOF, E_GETATTRD, E_JF, E_JMP,
       /* round 2: run-time strings, attributes / variables by name, comprehensions, list helpers, input focus, actions */
       E_STROF, E_INTOF, E_FLTOF, E_CAT, E_FMT, E_GETATTRN, E_SETATTRN, E_STORE, E_ITER, E_CAPPEND, E_CSET, E_CEND, E_AGG,
       E_INFOCUS, E_RUNACT, E_MEASURE, E_NONE, E_AUDPOS, E_COPY };       /* (E_COPY was 24, vn.c's E_SCRSHOWN: dict(x) never worked) */
static double aud_pos(const char *ch);
static void s_measure_screen(int sid, float aw, float ah, float *w, float *h);
enum { VT_INT, VT_STR, VT_LIST, VT_DICT, VT_FLT, VT_OBJ, VT_CLS, VT_NONE = 8 };     /* VT_NONE: Python's None (value 0; not equal to 0) */
#define IS_HEAP(f) ((f) == VT_LIST || (f) == VT_DICT || (f) == VT_OBJ)

typedef struct { int cnt, cap; int *v; unsigned char *f; short cls; unsigned char kind, mark; } HObj;
static HObj *hp; static int nhp, hp_cap, hp_free = -1, hp_count, hp_count_peak, hp_gcs;
static unsigned hp_bytes, hp_peak, hp_gc_at = 96u << 10, hp_limit = 512u << 10, hp_gc_us, hp_gc_last;
static int hp_full_warned, gc_lock;
static void py_gc(void);

static HObj *H(int h) { return h > 0 && h < nhp && hp[h].kind ? &hp[h] : &hp[0]; }    /* hp[0]: an empty list */
static int h_ok(int h, int f) { return IS_HEAP(f) && h > 0 && h < nhp && hp[h].kind; }
static int h_new(int kind, int cls, int cap) {
	if (!hp) { hp_cap = 256; hp = calloc(hp_cap, sizeof(HObj)); if (!hp) return 0; hp[0].kind = 2; nhp = 1; }
	if (hp_bytes > hp_gc_at) py_gc();
	if (hp_bytes > hp_limit) {          /* full: None (a collection is retried at most every 20 ms, not on every attempt) */
		if (!hp_full_warned++) lr_printf("warn", "python heap full (%u KB, %d objects): new objects are None", hp_bytes >> 10, hp_count);
		if (now_us() - hp_gc_last > 20000) py_gc();
		if (hp_bytes > hp_limit) return 0;
	}
	int h = hp_free;
	if (h > 0) hp_free = hp[h].cnt;
	else {
		if (nhp == hp_cap) { HObj *n2 = realloc(hp, hp_cap * 2 * sizeof(HObj)); if (!n2) return 0; memset(n2 + hp_cap, 0, hp_cap * sizeof(HObj)); hp = n2; hp_cap *= 2; }
		h = nhp++;
	}
	HObj *o = &hp[h]; memset(o, 0, sizeof *o); o->kind = (unsigned char)kind; o->cls = (short)cls;
	if (cap > 0) { o->v = malloc(cap * 4); o->f = malloc(cap); if (o->v && o->f) o->cap = cap; }
	hp_bytes += sizeof(HObj) + o->cap * 5; hp_count++;
	if (hp_bytes > hp_peak) hp_peak = hp_bytes;
	if (hp_count > hp_count_peak) hp_count_peak = hp_count;
	return h;
}
static void h_push(int h, int v, int f) {
	if (h <= 0 || h >= nhp || !hp[h].kind) return;
	HObj *l = &hp[h];
	if (l->cnt == l->cap) {
		int c = l->cap ? l->cap * 2 : 4; int *nv = realloc(l->v, c * 4); if (!nv) return; l->v = nv;
		unsigned char *nf = realloc(l->f, c); if (!nf) return; l->f = nf;
		hp_bytes += (c - l->cap) * 5; l->cap = c;
		if (hp_bytes > hp_peak) hp_peak = hp_bytes;
	}
	l->v[l->cnt] = v; l->f[l->cnt] = (unsigned char)f; l->cnt++;
}
static int h_copy(int h, int f) {           /* shallow copy (list(x), x[:], dict(x), copy) */
	int n = H(h)->cnt, r = h_new(f == VT_DICT ? 3 : 2, -1, n);
	for (int i = 0; i < H(h)->cnt; i++) h_push(r, H(h)->v[i], H(h)->f[i]);
	return r;
}
static int str_same(int a, int b) { return a == b || !strcmp(str[a < nstr && a >= 0 ? a : nstr], str[b < nstr && b >= 0 ? b : nstr]); }
static int v_eq(int a, int af, int b, int bf, int depth) {
	if (af == VT_NONE || bf == VT_NONE) return af == bf;
	if (af == VT_STR && bf == VT_STR) return str_same(a, b);
	if (af == VT_FLT || bf == VT_FLT) { if ((af != VT_INT && af != VT_FLT) || (bf != VT_INT && bf != VT_FLT)) return 0; return vf(a, af) == vf(b, bf); }
	if ((af == VT_LIST && bf == VT_LIST) || (af == VT_DICT && bf == VT_DICT)) {     /* by content */
		if (a == b) return 1;
		HObj *x = H(a), *y = H(b);
		if (x->cnt != y->cnt || depth > 8) return 0;
		for (int i = 0; i < x->cnt; i++) if (!v_eq(H(a)->v[i], H(a)->f[i], H(b)->v[i], H(b)->f[i], depth + 1)) return 0;
		return 1;
	}
	if ((af == VT_STR) != (bf == VT_STR) || IS_HEAP(af) != IS_HEAP(bf) || (af == VT_CLS) != (bf == VT_CLS)) return 0;
	return a == b;
}
static int truth(int v, int f) {
	if (f == VT_LIST || f == VT_DICT) return H(v)->cnt > 0;
	if (f == VT_OBJ || f == VT_CLS) return 1;
	if (f == VT_FLT) return (v & 0x7fffffff) != 0;
	if (f == VT_STR) return v >= 0 && v < nstr && str[v][0];
	return v != 0;
}
static int h_find(int h, int kind, int v, int f) {     /* index of v (dict/instance: of the key), -1 */
	HObj *l = H(h); int step = kind == 2 ? 1 : 2;
	for (int i = 0; i < l->cnt; i += step) if (v_eq(l->v[i], l->f[i], v, f, 0)) return i;
	return -1;
}
static int attr_find(int h, int sid) {                 /* instances / class holders: keys are interned name ids */
	HObj *l = H(h);
	for (int i = 0; i < l->cnt; i += 2) if (l->v[i] == sid && l->f[i] == VT_STR) return i;
	for (int i = 0; i < l->cnt; i += 2) if (l->f[i] == VT_STR && str_same(l->v[i], sid)) return i;     /* loaded from a save */
	return -1;
}

/* ---- classes and subroutines (PYC1 section) */
typedef struct { int pc, np, nl, nd, name; int *def; } Sub;
typedef struct { int name, base, nm, na, obj; int *m; int *a; } Cls;      /* m: (name, sub, kind)*nm  a: (name, expr)*na */
static Sub *subs; static int nsub; static Cls *clss; static int ncls; static int init_sub = -1;
static int pyc_load(const int *w, int nw) {
	int i = 0;
#define NX() (i < nw ? w[i++] : 0)
	nsub = NX(); if (nsub < 0 || nsub > 100000) { nsub = 0; return -1; }
	subs = calloc(nsub + 1, sizeof(Sub));
	for (int k = 0; k < nsub; k++) {
		Sub *s = &subs[k]; s->pc = NX(); s->np = NX(); s->nl = NX(); s->nd = NX(); s->name = NX();
		if (s->nd < 0 || s->nd > s->np || s->nl < s->np || s->nl > 255) { s->nd = 0; s->nl = s->np < 0 ? 0 : s->np; }
		s->def = malloc(s->nd * 4 + 4); for (int j = 0; j < s->nd; j++) s->def[j] = NX();
	}
	ncls = NX(); if (ncls < 0 || ncls > 10000) { ncls = 0; return -1; }
	clss = calloc(ncls + 1, sizeof(Cls));
	for (int k = 0; k < ncls; k++) {
		Cls *c = &clss[k]; c->name = NX(); c->base = NX(); c->nm = NX();
		if (c->nm < 0 || c->nm > 4096) c->nm = 0;
		c->m = malloc(c->nm * 12 + 4); for (int j = 0; j < c->nm * 3; j++) c->m[j] = NX();
		c->na = NX(); if (c->na < 0 || c->na > 4096) c->na = 0;
		c->a = malloc(c->na * 8 + 4); for (int j = 0; j < c->na * 2; j++) c->a[j] = NX();
	}
	init_sub = NX();
#undef NX
	return 0;
}
static int cls_attr_obj(int c) { return c >= 0 && c < ncls ? clss[c].obj : 0; }
/* method (kind 0), property getter (1), static method (2) by name through the base chain; -1 */
static int find_method(int c, int sid, int *kind) {
	for (int d = 0; c >= 0 && c < ncls && d < 32; c = clss[c].base, d++) {
		for (int j = 0; j < clss[c].nm; j++) if (clss[c].m[j * 3] == sid) { if (kind) *kind = clss[c].m[j * 3 + 2]; return clss[c].m[j * 3 + 1]; }
	}
	return -1;
}
static int is_sub(int c, int base) { for (int d = 0; c >= 0 && c < ncls && d < 32; c = clss[c].base, d++) if (c == base) return 1; return 0; }

/* ---- call frames */
#define FR_MAX 2048
static int fr_v[FR_MAX]; static unsigned char fr_f[FR_MAX]; static int fr_base, fr_top, sub_depth, sub_done, sub_rv, sub_rf;
static unsigned py_calls;
static void run(void);
static int eval(int e);
static void frame_fill(Sub *s, int base, const int *av, const unsigned char *af, int na) {
	for (int i = 0; i < s->nl; i++) { fr_v[base + i] = 0; fr_f[base + i] = 0; }
	for (int i = 0; i < s->np && i < na; i++) { fr_v[base + i] = av[i]; fr_f[base + i] = af[i]; }
	fr_top = base + s->nl;
	for (int i = na; i < s->np; i++) {      /* defaults (constants of the def line, evaluated per call) */
		int k = i - (s->np - s->nd);
		if (k >= 0) { eval(s->def[k]); fr_v[base + i] = expr_id; fr_f[base + i] = (unsigned char)expr_str; }
	}
}
static int call_sub(int si, const int *av, const unsigned char *af, int na, int *rf) {
	*rf = 0;
	if (si < 0 || si >= nsub) return 0;
	Sub *s = &subs[si];
	if (sub_depth >= 40 || fr_top + s->nl > FR_MAX) { static int w; if (!w++) lr_printf("warn", "python: calls nested too deep (%s)", str[s->name < nstr && s->name >= 0 ? s->name : nstr]); return 0; }
	int base = fr_top;
	frame_fill(s, base, av, af, na);
	int sv_pc = pc, sv_state = state, sv_base = fr_base;
	fr_base = base; sub_depth++; pc = s->pc; state = ST_RUN; py_calls++;
	for (int guard = 0;; guard++) {
		run();
		if (sub_done) break;
		if (state != ST_RUN || guard > 100) { lr_printf("warn", "python: %s did not finish (state %d)", str[s->name < nstr && s->name >= 0 ? s->name : nstr], state); break; }
	}
	int rv = sub_done ? sub_rv : 0; *rf = sub_done ? sub_rf : 0;
	sub_done = 0; sub_depth--; fr_base = sv_base; fr_top = base; pc = sv_pc; state = sv_state;
	return rv;
}
/* VM-level calls (OP_SCALL): a statement-level call of a function / method that may interact (say, pause, call
 * screen ...) runs in the main loop with its frame on this stack, so interactions inside it work like label code */
#define VF_MAX 32
typedef struct { int ret_pc, base, sd, call_pc; } VFrame;
static VFrame vfr[VF_MAX]; static int nvf, vm_call_req, vm_call_es, vm_target = -1, vm_ret_pc, vm_call_pc;
static int vm_enter(int si, const int *av, const unsigned char *af, int na) {
	if (si < 0 || si >= nsub || nvf >= VF_MAX || fr_top + subs[si].nl > FR_MAX) return 0;
	Sub *s = &subs[si];
	VFrame *f = &vfr[nvf++]; f->ret_pc = vm_ret_pc; f->base = fr_base; f->sd = sub_depth; f->call_pc = vm_call_pc;
	int base = fr_top; vm_call_req = 0;
	frame_fill(s, base, av, af, na);
	fr_base = base; vm_target = s->pc; py_calls++;
	return 1;
}
static void vm_frames_clear(void) { if (!sub_depth) { nvf = 0; fr_base = fr_top = 0; } }

/* ---- run-time strings (str(), +, %, .format / f-strings, string methods): string ids above the script's own.
 * str[nstr_base] stays "" (the old out-of-range target), new ones get nstr_base + 1 ...; str[nstr] is always "".
 * Freed by the GC (marked like objects: VT_STR values in variables, frames, stacks and inside objects). */
static int nstr_base = -1, str_cap, rs_live, rs_free = -1, *rs_nextf; static unsigned char *rs_mk;
static char rs_empty[1];
static int in_focus, in_focus_f, in_focus_how;   /* in_focus_how: the last InputValue action (1 Enable, 0 Disable, 2 Toggle) */           /* screen input: the InputValue with the keyboard (E_INFOCUS) */
static const char *S_(int v) { return str[v >= 0 && v < nstr ? v : nstr]; }
static int rs_new(const char *s, int len) {
	if (nstr_base < 0) {
		nstr_base = nstr; str_cap = nstr + 64;
		char **n2 = realloc(str, (str_cap + 1) * sizeof(char *)); if (!n2) { str_cap = 0; return nstr_base; } str = n2;
		rs_nextf = calloc(str_cap + 1, 4); rs_mk = calloc(str_cap + 1, 1);
		str[nstr_base] = rs_empty; nstr = nstr_base + 1; str[nstr] = rs_empty;
	}
	if (len < 0) len = strlen(s);
	if (hp_bytes > hp_gc_at) py_gc();
	if (hp_bytes > hp_limit) { if (now_us() - hp_gc_last > 20000) py_gc(); if (hp_bytes > hp_limit) return nstr_base; }
	char *m = malloc(len + 1); if (!m) return nstr_base;
	memcpy(m, s, len); m[len] = 0;
	int id = rs_free;
	if (id > nstr_base) rs_free = rs_nextf[id];
	else {
		if (nstr + 1 >= str_cap) {
			int nc = str_cap * 2; char **n2 = realloc(str, (nc + 1) * sizeof(char *)); int *nn = realloc(rs_nextf, (nc + 1) * 4); unsigned char *nm = realloc(rs_mk, nc + 1);
			if (n2) str = n2; if (nn) rs_nextf = nn; if (nm) rs_mk = nm;
			if (!n2 || !nn || !nm) { free(m); return nstr_base; }
			memset(rs_mk + str_cap + 1, 0, nc - str_cap); str_cap = nc;
		}
		id = nstr++; str[nstr] = rs_empty;
	}
	str[id] = m; rs_mk[id] = 0; rs_live++;
	hp_bytes += len + 17; if (hp_bytes > hp_peak) hp_peak = hp_bytes;
	return id;
}
static void rs_markid(int v) { if (nstr_base >= 0 && v > nstr_base && v < nstr) rs_mk[v] = 1; }
static int rs_sweep(void) {
	int freed = 0;
	if (nstr_base < 0) return 0;
	for (int i = nstr_base + 1; i < nstr; i++) {
		if (str[i] == rs_empty) continue;
		if (rs_mk[i]) { rs_mk[i] = 0; continue; }
		hp_bytes -= strlen(str[i]) + 17; free(str[i]); str[i] = rs_empty; rs_nextf[i] = rs_free; rs_free = i; rs_live--; freed++;
	}
	return freed;
}
/* str(x): Python's printable form (floats keep a ".0") */
static int v_repr(int v, int f, char *o, int n, int depth);
static int v_str(int v, int f, char *o, int n) {
	if (f == VT_STR) return snprintf(o, n, "%s", S_(v));
	if (f == VT_FLT) {
		int k = snprintf(o, n, "%.12g", vf(v, 4));
		if (k > 0 && k < n - 2 && !strpbrk(o, ".eninf")) { o[k++] = '.'; o[k++] = '0'; o[k] = 0; }
		return k;
	}
	return v_repr(v, f, o, n, 0);
}
static int rs_of(int v, int f) {          /* a string id for the value (strings stay themselves) */
	if (f == VT_STR) return v;
	char b[512]; int k = v_str(v, f, b, sizeof b); return rs_new(b, k < (int)sizeof b ? k : (int)sizeof b - 1);
}
/* growable text buffer on the C heap (no GC while it is built) */
typedef struct { char *p; int n, cap; } SB;
static void sb_put(SB *b, const char *s, int l) {
	if (l < 0) l = strlen(s);
	if (b->n + l + 1 > b->cap) { int c = (b->n + l + 1) * 2; char *q = realloc(b->p, c); if (!q) return; b->p = q; b->cap = c; }
	memcpy(b->p + b->n, s, l); b->n += l; b->p[b->n] = 0;
}
static int sb_done(SB *b) { int id = rs_new(b->p ? b->p : "", b->n); free(b->p); return id; }
/* one value through a C printf format the converter built from a Python format spec ("%05d", "%.2f", "%-8s") */
static void fmt_one(SB *b, const char *spec, int v, int f) {
	char out[512]; int l = strlen(spec); char cv = l ? spec[l - 1] : 's';
	if (cv == 'd' || cv == 'i' || cv == 'x' || cv == 'X' || cv == 'o' || cv == 'c') l = snprintf(out, sizeof out, spec, f == VT_FLT ? (int)vf(v, 4) : v);
	else if (cv == 'f' || cv == 'F' || cv == 'e' || cv == 'E' || cv == 'g' || cv == 'G') l = snprintf(out, sizeof out, spec, (double)vf(v, f));
	else if (cv == 'r') { char t[480]; v_repr(v, f, t, sizeof t, 1); l = snprintf(out, sizeof out, "%s", t); }
	else { char t[480]; v_str(v, f, t, sizeof t); char sp[24]; snprintf(sp, sizeof sp, "%.*ss", l > 1 && l < 20 ? l - 1 : 1, spec); l = snprintf(out, sizeof out, sp, t); }
	sb_put(b, out, l < (int)sizeof out ? l : (int)sizeof out - 1);
}
/* "fmt" % args at run time: %s %d %i %f %.Nf %r %x %%, widths / flags; args = one value or a list (tuple) */
static int str_percent(int fs, int av, int af) {
	const char *p = S_(fs); SB b = { 0 }; int ai = 0;
	int many = af == VT_LIST && h_ok(av, VT_LIST);
	while (*p) {
		if (*p != '%') { const char *q = strchr(p, '%'); int l = q ? (int)(q - p) : (int)strlen(p); sb_put(&b, p, l); p += l; continue; }
		if (p[1] == '%') { sb_put(&b, "%", 1); p += 2; continue; }
		char spec[24]; int k = 0; spec[k++] = *p++;
		while (*p && strchr("-+ #0123456789.", *p) && k < 20) spec[k++] = *p++;
		if (!*p) break;
		spec[k++] = *p == 'u' ? 'd' : *p; spec[k] = 0; p++;
		int v = av, f = af;
		if (many) { if (ai < H(av)->cnt) { v = H(av)->v[ai]; f = H(av)->f[ai]; } else { v = 0; f = 0; } }
		ai++;
		fmt_one(&b, spec, v, f);
	}
	return sb_done(&b);
}

/* ---- GC */
static int *es_v[48], *es_f[48], *es_n[48], es_depth;   /* running eval() stacks */
static int tmp_root[16], tmp_rootf[16], ntmp, tmp_s[4], ntmp_s;
static void scr_gc_roots(void (*mark)(int, int));
static int *gc_work, gc_nwork, gc_capwork;
static void rs_markid(int v);
static void gc_mark(int v, int f) {
	if (f == VT_STR) { rs_markid(v); return; }
	if (!h_ok(v, f) || hp[v].mark) return;
	hp[v].mark = 1;
	if (gc_nwork == gc_capwork) { int c = gc_capwork ? gc_capwork * 2 : 256; int *nw = realloc(gc_work, c * 4); if (!nw) return; gc_work = nw; gc_capwork = c; }
	gc_work[gc_nwork++] = v;
}
static void py_gc(void) {
	if (!hp || gc_lock) return;
	unsigned t0 = now_us(); gc_nwork = 0; int freed_s;
	gc_mark(in_focus, in_focus_f);
	for (int i = 0; i < nvar; i++) gc_mark(vars[i], var_str[i]);
	for (int i = 0; i < fr_top; i++) gc_mark(fr_v[i], fr_f[i]);
	for (int d = 0; d < es_depth; d++) for (int i = 0; i < *es_n[d] && i < 32; i++) gc_mark(es_v[d][i], es_f[d][i]);
	for (int i = 0; i < ntmp; i++) gc_mark(tmp_root[i], tmp_rootf[i]);
	for (int c = 0; c < ncls; c++) if (clss[c].obj) gc_mark(clss[c].obj, VT_OBJ);
	gc_mark(sub_rv, sub_rf); gc_mark(expr_id, expr_str);
	for (int i = 0; i < ntmp_s; i++) gc_mark(tmp_s[i], VT_STR);
	scr_gc_roots(gc_mark);
	while (gc_nwork) {
		HObj *o = &hp[gc_work[--gc_nwork]];
		for (int i = 0; i < o->cnt; i++) if (IS_HEAP(o->f[i]) || o->f[i] == VT_STR) gc_mark(o->v[i], o->f[i]);
	}
	freed_s = rs_sweep();
	int freed = 0;
	for (int h = 1; h < nhp; h++) {
		HObj *o = &hp[h];
		if (!o->kind) continue;
		if (o->mark) { o->mark = 0; continue; }
		hp_bytes -= sizeof(HObj) + o->cap * 5; free(o->v); free(o->f); memset(o, 0, sizeof *o);
		o->cnt = hp_free; hp_free = h; hp_count--; freed++;
	}
	hp_gc_at = hp_bytes * 2 > (96u << 10) ? hp_bytes * 2 : (96u << 10);
	if (hp_gc_at > hp_limit - hp_limit / 8) hp_gc_at = hp_limit - hp_limit / 8;
	if (hp_gc_at < hp_bytes + hp_limit / 16) hp_gc_at = hp_bytes + hp_limit / 16;     /* nearly full: not on every allocation */
	hp_gcs++; hp_gc_us += now_us() - t0; hp_gc_last = now_us();
	if (hp_gcs <= 3 || (debug_flags & 4096)) lr_printf("py", "gc #%d: freed %d objects %d strings, live %d objects %d strings %u KB, %u us", hp_gcs, freed, freed_s, hp_count, rs_live, hp_bytes >> 10, now_us() - t0);
}

/* ---- attributes */
static int get_attr(int v, int f, int sid, int *rf) {
	*rf = 0;
	int h = f == VT_OBJ ? v : f == VT_CLS ? cls_attr_obj(v) : 0, c = f == VT_OBJ ? H(v)->cls : f == VT_CLS ? v : -1;
	if (!h_ok(h, VT_OBJ)) return 0;
	int i = attr_find(h, sid);
	if (i >= 0) { *rf = H(h)->f[i + 1]; return H(h)->v[i + 1]; }
	for (int b = c, d = 0; b >= 0 && b < ncls && d < 32; b = clss[b].base, d++) {   /* class attributes */
		int o = clss[b].obj; if (!o) continue;
		int j = attr_find(o, sid); if (j >= 0) { *rf = H(o)->f[j + 1]; return H(o)->v[j + 1]; }
	}
	int kind = 0, m = find_method(c, sid, &kind);
	if (m >= 0 && kind == 1 && f == VT_OBJ) { int a = v; unsigned char af = VT_OBJ; return call_sub(m, &a, &af, 1, rf); }   /* @property */
	return 0;
}
static void set_attr(int v, int f, int sid, int x, int xf) {
	int h = f == VT_OBJ ? v : f == VT_CLS ? cls_attr_obj(v) : 0;
	if (!h_ok(h, VT_OBJ)) { static int w; if (!w++) lr_printf("warn", "python: attribute %s set on a non-object", str[sid >= 0 && sid < nstr ? sid : nstr]); return; }
	int i = attr_find(h, sid);
	if (i >= 0) { hp[h].v[i + 1] = x; hp[h].f[i + 1] = (unsigned char)xf; return; }
	h_push(h, sid, VT_STR); h_push(h, x, xf);
}

/* ---- printable form (print / renpy.log, [list] interpolation) */
static int v_repr(int v, int f, char *o, int n, int depth) {
	if (n <= 1) return 0;
	switch (f) {
	case VT_STR: return snprintf(o, n, depth ? "'%s'" : "%s", str[v >= 0 && v < nstr ? v : nstr]);
	case VT_FLT: return v_str(v, f, o, n);
	case VT_CLS: return snprintf(o, n, "<class %s>", v >= 0 && v < ncls ? str[clss[v].name] : "?");
	case VT_NONE: return snprintf(o, n, "None");
	case VT_LIST: case VT_DICT: case VT_OBJ: {
		HObj *l = H(v); int k = 0;
		if (f == VT_OBJ) return snprintf(o, n, "<%s object>", l->cls >= 0 && l->cls < ncls ? str[clss[l->cls].name] : "?");
		if (depth > 4) return snprintf(o, n, "...");
		k += snprintf(o + k, n - k, f == VT_LIST ? "[" : "{");
		for (int i = 0; i < H(v)->cnt && k < n - 4; i++) {
			if (i) k += snprintf(o + k, n - k, f == VT_DICT && (i & 1) ? ": " : ", ");
			k += v_repr(H(v)->v[i], H(v)->f[i], o + k, n - k, depth + 1);
		}
		if (k < n - 1) k += snprintf(o + k, n - k, f == VT_LIST ? "]" : "}");
		return k < n ? k : n - 1; }
	default: return snprintf(o, n, "%d", v);
	}
}

/* ---- list / dict / string methods (E_MCALL builtin ids, convert.py BUILTIN_METHODS order) */
enum { B_NONE, B_APPEND, B_POP, B_REMOVE, B_INDEX, B_COUNT, B_INSERT, B_EXTEND, B_GET, B_KEYS, B_VALUES, B_ITEMS, B_COPY,
       B_CLEAR, B_UPDATE, B_SETDEFAULT, B_ADD, B_DISCARD, B_REVERSE, B_SORT, B_STARTSWITH, B_ENDSWITH,
       B_LOWER, B_UPPER, B_CAPITALIZE, B_TITLE, B_STRIP, B_LSTRIP, B_RSTRIP, B_REPLACE, B_SPLIT, B_JOIN, B_FIND, B_RFIND,
       B_ISDIGIT, B_ISALPHA, B_ISALNUM, B_ZFILL, B_SWAPCASE, B_ISUPPER, B_ISLOWER, B_LJUST, B_RJUST, B_CENTER, B_SPLITLINES,
       B_RSPLIT, B_ISSPACE, B_CASEFOLD };
static int v_lt(int a, int af, int b, int bf) {
	if (af == VT_STR && bf == VT_STR) return strcmp(str[a >= 0 && a < nstr ? a : nstr], str[b >= 0 && b < nstr ? b : nstr]) < 0;
	return vf(a, af) < vf(b, bf);
}

static int is_ws(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
static int str_method(int bid, int self, const int *av, const unsigned char *af, int na, int *rf) {
	const char *s = S_(self); int ls = strlen(s);
	const char *a0 = na > 0 && af[0] == VT_STR ? S_(av[0]) : NULL;
	*rf = VT_STR;
	switch (bid) {
	case B_LOWER: case B_UPPER: case B_SWAPCASE: case B_CAPITALIZE: case B_TITLE: case B_CASEFOLD: {
		char *t = malloc(ls + 1); if (!t) return self;
		for (int i = 0, word = 0; i <= ls; i++) {
			char c = s[i];
			if (bid == B_LOWER || bid == B_CASEFOLD) c = tolower((unsigned char)c);
			else if (bid == B_UPPER) c = toupper((unsigned char)c);
			else if (bid == B_SWAPCASE) c = isupper((unsigned char)c) ? tolower((unsigned char)c) : toupper((unsigned char)c);
			else if (bid == B_CAPITALIZE) c = i == 0 ? toupper((unsigned char)c) : tolower((unsigned char)c);
			else { c = word ? tolower((unsigned char)c) : toupper((unsigned char)c); word = isalpha((unsigned char)s[i]) != 0; }
			t[i] = c;
		}
		int r = rs_new(t, ls); free(t); return r; }
	case B_STRIP: case B_LSTRIP: case B_RSTRIP: {
		int a = 0, b = ls;
		#define STRIPC(c) (a0 ? strchr(a0, (c)) != NULL && (c) : is_ws(c))
		if (bid != B_RSTRIP) while (a < b && STRIPC(s[a])) a++;
		if (bid != B_LSTRIP) while (b > a && STRIPC(s[b - 1])) b--;
		#undef STRIPC
		return a == 0 && b == ls ? self : rs_new(s + a, b - a); }
	case B_REPLACE: {
		if (na < 2 || !a0 || af[1] != VT_STR || !*a0) return self;
		const char *nw = S_(av[1]); int lo = strlen(a0), ln = strlen(nw), cnt = na > 2 ? vi(av[2], af[2]) : -1;
		SB b = { 0 }; const char *p = s, *q;
		while (cnt != 0 && (q = strstr(p, a0))) { sb_put(&b, p, q - p); sb_put(&b, nw, ln); p = q + lo; if (cnt > 0) cnt--; }
		sb_put(&b, p, -1); return sb_done(&b); }
	case B_SPLIT: case B_RSPLIT: case B_SPLITLINES: {
		int r = h_new(2, -1, 4); if (ntmp < 16) { tmp_root[ntmp] = r; tmp_rootf[ntmp++] = VT_LIST; }
		int maxs = na > 1 ? vi(av[1], af[1]) : -1;
		const char *sep = bid == B_SPLITLINES ? "\n" : a0;
		const char *p = s;
		if (!sep) {                       /* whitespace runs, no empty parts */
			while (*p) {
				while (*p && is_ws(*p)) p++;
				if (!*p) break;
				const char *q = p; while (*q && !(maxs == 0 ? 0 : is_ws(*q))) q++;
				h_push(r, rs_new(p, q - p), VT_STR); if (maxs > 0) maxs--; p = q;
			}
		} else if (*sep) {
			int l = strlen(sep); const char *q;
			while (maxs != 0 && (q = strstr(p, sep))) { h_push(r, rs_new(p, q - p), VT_STR); p = q + l; if (maxs > 0) maxs--; }
			if (!(bid == B_SPLITLINES && !*p)) h_push(r, rs_new(p, -1), VT_STR);
		}
		if (ntmp) ntmp--;
		*rf = VT_LIST; return r; }
	case B_JOIN: {
		if (na < 1 || (af[0] != VT_LIST && af[0] != VT_DICT) || !h_ok(av[0], af[0])) return rs_new("", 0);
		SB b = { 0 }; int st = af[0] == VT_DICT ? 2 : 1;
		for (int i = 0; i < H(av[0])->cnt; i += st) { if (i) sb_put(&b, s, ls); char t[512]; int k = v_str(H(av[0])->v[i], H(av[0])->f[i], t, sizeof t); sb_put(&b, t, k < (int)sizeof t ? k : (int)sizeof t - 1); }
		return sb_done(&b); }
	case B_FIND: case B_RFIND: case B_INDEX: {
		*rf = 0; if (!a0) return -1;
		const char *q = strstr(s, a0);
		if (bid == B_RFIND) { const char *z = q; while (z) { q = z; z = *z ? strstr(z + 1, a0) : NULL; } }
		return q ? (int)(q - s) : -1; }
	case B_COUNT: { *rf = 0; if (!a0 || !*a0) return 0; int c = 0; for (const char *q = strstr(s, a0); q; q = strstr(q + strlen(a0), a0)) c++; return c; }
	case B_STARTSWITH: case B_ENDSWITH: { *rf = 0; if (!a0) return 0; int lp = strlen(a0); return lp <= ls && !memcmp(bid == B_STARTSWITH ? s : s + ls - lp, a0, lp); }
	case B_ISDIGIT: case B_ISALPHA: case B_ISALNUM: case B_ISUPPER: case B_ISLOWER: case B_ISSPACE: {
		*rf = 0; if (!ls) return 0; int cased = 0;
		for (int i = 0; i < ls; i++) {
			unsigned char c = s[i];
			if (bid == B_ISDIGIT && !isdigit(c)) return 0;
			if (bid == B_ISALPHA && !isalpha(c)) return 0;
			if (bid == B_ISALNUM && !isalnum(c)) return 0;
			if (bid == B_ISSPACE && !is_ws(c)) return 0;
			if (bid == B_ISUPPER) { if (islower(c)) return 0; if (isupper(c)) cased = 1; }
			if (bid == B_ISLOWER) { if (isupper(c)) return 0; if (islower(c)) cased = 1; }
		}
		return bid == B_ISUPPER || bid == B_ISLOWER ? cased : 1; }
	case B_ZFILL: case B_LJUST: case B_RJUST: case B_CENTER: {
		int w = na ? vi(av[0], af[0]) : 0; if (w <= ls) return self;
		char fill = bid == B_ZFILL ? '0' : na > 1 && af[1] == VT_STR && S_(av[1])[0] ? S_(av[1])[0] : ' ';
		char *t = malloc(w + 1); if (!t) return self;
		int pad = w - ls, left = bid == B_LJUST ? 0 : bid == B_CENTER ? pad / 2 : pad;
		int sign = bid == B_ZFILL && (s[0] == '-' || s[0] == '+');
		memset(t, fill, w);
		if (sign) { t[0] = s[0]; memcpy(t + left + 1, s + 1, ls - 1); } else memcpy(t + left, s, ls);
		int r = rs_new(t, w); free(t); return r; }
	}
	*rf = 0; return 0;
}
static int builtin(int bid, int self, int sf, const int *av, const unsigned char *af, int na, int *rf) {
	*rf = 0;
	if (sf == VT_STR) return str_method(bid, self, av, af, na, rf);
	if (bid == B_JOIN || bid == B_SPLIT) return 0;
	if (sf != VT_LIST && sf != VT_DICT) return 0;
	int kind = sf == VT_DICT ? 3 : 2, w = kind == 3 ? 2 : 1;
	if (!h_ok(self, sf)) return 0;
	switch (bid) {
	case B_APPEND: case B_ADD: if (na >= 1 && (bid == B_APPEND || h_find(self, kind, av[0], af[0]) < 0)) h_push(self, av[0], af[0]); return 0;
	case B_POP: {
		HObj *l = &hp[self];
		if (kind == 3) { int i = na ? h_find(self, 3, av[0], af[0]) : -1, r = na > 1 ? av[1] : 0; *rf = na > 1 ? af[1] : 0;
			if (i >= 0) { r = l->v[i + 1]; *rf = l->f[i + 1]; memmove(&l->v[i], &l->v[i + 2], (l->cnt - i - 2) * 4); memmove(&l->f[i], &l->f[i + 2], l->cnt - i - 2); l->cnt -= 2; }
			return r; }
		int i = na ? vi(av[0], af[0]) : l->cnt - 1; if (i < 0) i += l->cnt;
		if (i < 0 || i >= l->cnt) return 0;
		int r = l->v[i]; *rf = l->f[i];
		memmove(&l->v[i], &l->v[i + 1], (l->cnt - i - 1) * 4); memmove(&l->f[i], &l->f[i + 1], l->cnt - i - 1); l->cnt--;
		return r; }
	case B_REMOVE: case B_DISCARD: {
		if (!na) return 0; int i = h_find(self, kind, av[0], af[0]); HObj *l = &hp[self];
		if (i >= 0) { memmove(&l->v[i], &l->v[i + w], (l->cnt - i - w) * 4); memmove(&l->f[i], &l->f[i + w], l->cnt - i - w); l->cnt -= w; }
		return 0; }
	case B_INDEX: { int i = na ? h_find(self, kind, av[0], af[0]) : -1; if (i < 0) { static int wn; if (!wn++) lr_printf("warn", "python: list.index: value not in the list"); } return i < 0 ? -1 : i; }
	case B_COUNT: { int c = 0; if (na) for (int i = 0; i < H(self)->cnt; i++) if (v_eq(H(self)->v[i], H(self)->f[i], av[0], af[0], 0)) c++; return c; }
	case B_INSERT: {
		if (na < 2 || kind != 2) return 0;
		h_push(self, 0, 0); HObj *l = &hp[self]; int i = vi(av[0], af[0]);
		if (i < 0) i += l->cnt - 1; if (i < 0) i = 0; if (i > l->cnt - 1) i = l->cnt - 1;
		memmove(&l->v[i + 1], &l->v[i], (l->cnt - 1 - i) * 4); memmove(&l->f[i + 1], &l->f[i], l->cnt - 1 - i);
		l->v[i] = av[1]; l->f[i] = af[1]; return 0; }
	case B_EXTEND: case B_UPDATE:
		if (na && h_ok(av[0], af[0])) {
			for (int i = 0; i < H(av[0])->cnt; i += (kind == 3 ? 2 : 1)) {
				int kv = H(av[0])->v[i], kf = H(av[0])->f[i];
				if (kind == 2) { h_push(self, kv, kf); continue; }
				int j = h_find(self, 3, kv, kf);
				if (j >= 0) { hp[self].v[j + 1] = H(av[0])->v[i + 1]; hp[self].f[j + 1] = H(av[0])->f[i + 1]; }
				else { h_push(self, kv, kf); h_push(self, H(av[0])->v[i + 1], H(av[0])->f[i + 1]); }
			}
		}
		return 0;
	case B_GET: case B_SETDEFAULT: {
		if (!na || kind != 3) return 0;
		int i = h_find(self, 3, av[0], af[0]);
		if (i >= 0) { *rf = hp[self].f[i + 1]; return hp[self].v[i + 1]; }
		int d = na > 1 ? av[1] : 0; *rf = na > 1 ? af[1] : 0;
		if (bid == B_SETDEFAULT) { h_push(self, av[0], af[0]); h_push(self, d, *rf); }
		return d; }
	case B_KEYS: case B_VALUES: case B_ITEMS: {
		if (kind != 3) { *rf = VT_LIST; return h_copy(self, sf); }
		int r = h_new(2, -1, H(self)->cnt / 2); if (ntmp < 16) { tmp_root[ntmp] = r; tmp_rootf[ntmp++] = VT_LIST; }
		for (int i = 0; i + 1 < H(self)->cnt; i += 2) {
			if (bid == B_ITEMS) { int p = h_new(2, -1, 2); h_push(p, H(self)->v[i], H(self)->f[i]); h_push(p, H(self)->v[i + 1], H(self)->f[i + 1]); h_push(r, p, VT_LIST); }
			else h_push(r, H(self)->v[i + (bid == B_VALUES)], H(self)->f[i + (bid == B_VALUES)]);
		}
		if (ntmp) ntmp--;
		*rf = VT_LIST; return r; }
	case B_COPY: *rf = sf; return h_copy(self, sf);
	case B_CLEAR: hp[self].cnt = 0; return 0;
	case B_REVERSE: { HObj *l = &hp[self]; for (int i = 0, j = l->cnt - 1; i < j; i++, j--) { int t = l->v[i]; unsigned char tf = l->f[i]; l->v[i] = l->v[j]; l->f[i] = l->f[j]; l->v[j] = t; l->f[j] = tf; } return 0; }
	case B_SORT: { HObj *l = &hp[self];       /* insertion sort: game lists are short */
		for (int i = 1; i < l->cnt; i++) { int t = l->v[i]; unsigned char tf = l->f[i]; int j = i - 1;
			while (j >= 0 && v_lt(t, tf, l->v[j], l->f[j])) { l->v[j + 1] = l->v[j]; l->f[j + 1] = l->f[j]; j--; }
			l->v[j + 1] = t; l->f[j + 1] = tf; }
		return 0; }
	}
	return 0;
}


static int sx_find(const char *s);
static unsigned hstr(const char *s);
static void scr_run_actions_from_code(int off);
static void scr_flush_deferred(void);
static int in_open_pending;
static int *vbn_tab; static unsigned vbn_mask;
static int var_by_name(const char *nm) {        /* store variable by name (getattr(store, n), VariableInputValue) */
	if (!vbn_tab) {
		unsigned sz = 64; while (sz < (unsigned)nvar * 2) sz <<= 1;
		vbn_tab = malloc(sz * 4); if (!vbn_tab) return -1; memset(vbn_tab, 0xff, sz * 4); vbn_mask = sz - 1;
		for (int i = 0; i < nvar; i++) { unsigned h = hstr(S_(var_name[i])) & vbn_mask; while (vbn_tab[h] >= 0) h = (h + 1) & vbn_mask; vbn_tab[h] = i; }
	}
	unsigned h = hstr(nm) & vbn_mask;
	while (vbn_tab[h] >= 0) { if (!strcmp(S_(var_name[vbn_tab[h]]), nm)) return vbn_tab[h]; h = (h + 1) & vbn_mask; }
	return -1;
}

/* ---- the object opcodes of eval(): returns the next expression word, or -1 (malformed: eval gives up) */
static int py_op(int op, int e, int *st, int *sf, int *pn) {
	int n = *pn;
	switch (op) {
	case E_COPY: case E_LISTOF:
		if (!n) return -1;
		if (sf[n - 1] == VT_LIST || sf[n - 1] == VT_DICT) {
			int src = st[n - 1], r;
			if (op == E_LISTOF && sf[n - 1] == VT_DICT) { int rf2; r = builtin(B_KEYS, src, VT_DICT, NULL, NULL, 0, &rf2); }
			else r = h_copy(src, sf[n - 1]);
			st[n - 1] = r; if (op == E_LISTOF) sf[n - 1] = VT_LIST;
		} else if (op == E_LISTOF) { st[n - 1] = h_new(2, -1, 0); sf[n - 1] = VT_LIST; }
		break;
	case E_LOC: { int s = exprs[e++]; if (n < ES_MAX) { st[n] = fr_base + s < FR_MAX ? fr_v[fr_base + s] : 0; sf[n] = fr_base + s < FR_MAX ? fr_f[fr_base + s] : 0; n++; } break; }
	case E_CLASS: if (n < ES_MAX) { st[n] = exprs[e]; sf[n] = VT_CLS; n++; } e++; break;
	case E_GETATTR: case E_GETATTRD: {
		int sid = exprs[e++], fb = op == E_GETATTR ? exprs[e++] : -1, d = 0, df = 0;
		if (op == E_GETATTRD) { if (n < 2) return -1; n--; d = st[n]; df = sf[n]; }
		if (!n) return -1;
		int v = st[n - 1], f = sf[n - 1], rf;
		if (f == VT_OBJ || f == VT_CLS) {
			int r = get_attr(v, f, sid, &rf);
			if (!rf && !r && op == E_GETATTRD && attr_find(f == VT_OBJ ? v : cls_attr_obj(v), sid) < 0) { r = d; rf = df; }
			st[n - 1] = r; sf[n - 1] = rf;
		} else if (fb >= 0 && fb < nvar) { st[n - 1] = vars[fb]; sf[n - 1] = var_str[fb]; }     /* a dotted store name (not an object) */
		else { st[n - 1] = d; sf[n - 1] = df; }
		break; }
	case E_SETATTR: {
		int sid = exprs[e++], fb = exprs[e++];
		if (n < 2) return -1;
		int x = st[n - 1], xf = sf[n - 1], v = st[n - 2], f = sf[n - 2];
		if (f == VT_OBJ || f == VT_CLS) set_attr(v, f, sid, x, xf);
		else if (fb >= 0 && fb < nvar) { vars[fb] = x; var_str[fb] = (unsigned char)xf; if (is_pers && is_pers[fb]) pers_dirty = 1; }
		else set_attr(v, f, sid, x, xf);
		n--; st[n - 1] = x; sf[n - 1] = xf; break; }
	case E_HASATTR: {
		int sid = exprs[e++]; if (!n) return -1;
		int v = st[n - 1], f = sf[n - 1], r = 0;
		if (f == VT_OBJ || f == VT_CLS) {
			int c = f == VT_OBJ ? H(v)->cls : v;
			r = (f == VT_OBJ && attr_find(v, sid) >= 0) || find_method(c, sid, NULL) >= 0;
			for (int b = c, dd = 0; !r && b >= 0 && b < ncls && dd < 32; b = clss[b].base, dd++) r = clss[b].obj && attr_find(clss[b].obj, sid) >= 0;
		}
		st[n - 1] = r; sf[n - 1] = 0; break; }
	case E_ISINST: { int c = exprs[e++]; if (!n) return -1; st[n - 1] = sf[n - 1] == VT_OBJ && is_sub(H(st[n - 1])->cls, c); sf[n - 1] = 0; break; }
	case E_TYPEIS: {          /* 1 int, 2 str, 3 list, 4 dict, 5 float, 6 bool-or-int, 7 callable/other */
		int k = exprs[e++]; if (!n) return -1; int f = sf[n - 1];
		st[n - 1] = (k == 1 || k == 6) ? f == VT_INT : k == 2 ? f == VT_STR : k == 3 ? f == VT_LIST : k == 4 ? f == VT_DICT : k == 5 ? f == VT_FLT : 0;
		sf[n - 1] = 0; break; }
	case E_SLICE: {
		int mask = exprs[e++]; if (n < 3) return -1;
		int x = st[n - 3], xf = sf[n - 3], a = vi(st[n - 2], sf[n - 2]), b = vi(st[n - 1], sf[n - 1]);
		n -= 2;
		int len = xf == VT_STR ? (int)strlen(S_(x)) : H(x)->cnt;
		if (!(mask & 1)) a = 0; if (!(mask & 2)) b = len;
		if (a < 0) a += len; if (b < 0) b += len; if (a < 0) a = 0; if (b > len) b = len;
		n++;                                   /* x stays rooted while allocating */
		if (xf == VT_STR) { int r = rs_new(S_(x) + (b > a ? a : 0), b > a ? b - a : 0); n--; st[n - 1] = r; sf[n - 1] = VT_STR; break; }
		int r = h_new(2, -1, b > a ? b - a : 0); n--;
		for (int i = a; i < b; i++) h_push(r, H(x)->v[i], H(x)->f[i]);
		st[n - 1] = r; sf[n - 1] = VT_LIST; break; }
	case E_NEW: case E_CALL: case E_MCALL: {
		int a1 = exprs[e++], na = exprs[e++], a3 = op != E_CALL ? exprs[e++] : 0;
		int recv = op == E_MCALL ? 1 : 0;
		if (na < 0 || na > 15 || n < na + recv) return -1;
		int av[17]; unsigned char af[17]; int k = 0, rf = 0, r = 0;
		int base = n - na - recv;
		if (op == E_NEW) {
			int h = h_new(5, a1, 8);
			av[k] = h; af[k++] = VT_OBJ;
			for (int i = 0; i < na; i++) { av[k] = st[base + i]; af[k++] = (unsigned char)sf[base + i]; }
			n = base; st[n] = h; sf[n] = h ? VT_OBJ : 0; n++;       /* rooted while __init__ runs */
			if (h && a3 >= 0) { *pn = n; call_sub(a3, av, af, k, &rf); }
			break;
		}
		int vmc = vm_call_req && es_depth == vm_call_es && exprs[e] == E_END;     /* OP_SCALL's own call */
		if (op == E_CALL) {
			for (int i = 0; i < na; i++) { av[k] = st[base + i]; af[k++] = (unsigned char)sf[base + i]; }
			*pn = n; if (!(vmc && vm_enter(a1, av, af, k))) r = call_sub(a1, av, af, k, &rf);
		} else {
			int self = st[base], selff = sf[base], kind = 0, m = -1;
			if (selff == VT_OBJ || selff == VT_CLS) m = find_method(selff == VT_OBJ ? H(self)->cls : self, a1, &kind);
			if (m >= 0) {
				if (selff == VT_OBJ && kind != 2) { av[k] = self; af[k++] = VT_OBJ; }
				for (int i = 0; i < na; i++) { av[k] = st[base + 1 + i]; af[k++] = (unsigned char)sf[base + 1 + i]; }
				*pn = n; if (!(vmc && vm_enter(m, av, af, k))) r = call_sub(m, av, af, k, &rf);
			} else if (a3) {
				for (int i = 0; i < na; i++) { av[k] = st[base + 1 + i]; af[k++] = (unsigned char)sf[base + 1 + i]; }
				r = builtin(a3, self, selff, av, af, k, &rf);
			} else { static int w; if (w++ < 8) lr_printf("warn", "python: no method %s on a %s value", str[a1 >= 0 && a1 < nstr ? a1 : nstr], selff == VT_OBJ ? "object" : "non-object"); }
		}
		n = base; st[n] = r; sf[n] = rf; n++; break; }
	case E_STROF: if (!n) return -1; if (sf[n - 1] != VT_STR) { st[n - 1] = rs_of(st[n - 1], sf[n - 1]); sf[n - 1] = VT_STR; } break;
	case E_AUDPOS: {              /* renpy.music.get_pos(channel) -> seconds, None when nothing plays */
		if (!n) return -1; double p = aud_pos(sf[n - 1] == VT_STR ? S_(st[n - 1]) : "music");
		if (p < 0) { st[n - 1] = 0; sf[n - 1] = VT_NONE; } else { st[n - 1] = fv((float)p); sf[n - 1] = VT_FLT; }
		break; }
	case E_INTOF: case E_FLTOF: {
		if (!n) return -1; int v = st[n - 1], f = sf[n - 1];
		if (f == VT_STR) {
			const char *t = S_(v); char *end;
			if (op == E_INTOF) { long x = strtol(t, &end, 10); if (end == t) { float y = strtof(t, &end); x = (long)y; } st[n - 1] = (int)x; sf[n - 1] = 0; }
			else { st[n - 1] = fv(strtof(t, &end)); sf[n - 1] = VT_FLT; }
		} else if (op == E_INTOF) { st[n - 1] = vi(v, f); sf[n - 1] = 0; }
		else { st[n - 1] = fv(vf(v, f)); sf[n - 1] = VT_FLT; }
		break; }
	case E_CAT: {                 /* k values -> one string (each through str()) */
		int k = exprs[e++]; if (k < 0 || n < k) return -1;
		SB b = { 0 };
		for (int i = n - k; i < n; i++) { if (sf[i] == VT_STR) sb_put(&b, S_(st[i]), -1); else { char t[512]; int l = v_str(st[i], sf[i], t, sizeof t); sb_put(&b, t, l < (int)sizeof t ? l : (int)sizeof t - 1); } }
		int r = sb_done(&b);                  /* the parts stay on the (rooted) stack while it allocates */
		n -= k; st[n] = r; sf[n] = VT_STR; n++; break; }
	case E_FMT: {
		int sid = exprs[e++]; if (!n) return -1;
		SB b = { 0 }; fmt_one(&b, S_(sid), st[n - 1], sf[n - 1]);
		st[n - 1] = sb_done(&b); sf[n - 1] = VT_STR; break; }
	case E_GETATTRN: case E_SETATTRN: {         /* getattr(o, name) / setattr(o, name, v) with a run-time name; not an object: the store variable */
		int need = op == E_SETATTRN ? 3 : 2; if (n < need) return -1;
		int b = n - need, v = st[b], f = sf[b], nm = st[b + 1], nf = sf[b + 1], rf = 0, r = 0;
		if (nf != VT_STR) { n = b; st[n] = 0; sf[n] = 0; n++; break; }
		if (f == VT_OBJ || f == VT_CLS) {
			int sid = sx_find(S_(nm)); if (sid < 0) sid = nm;
			if (op == E_SETATTRN) { set_attr(v, f, sid, st[b + 2], sf[b + 2]); r = st[b + 2]; rf = sf[b + 2]; }
			else r = get_attr(v, f, sid, &rf);
		} else {
			int vi2 = var_by_name(S_(nm));
			if (vi2 >= 0 && op == E_SETATTRN) { vars[vi2] = st[b + 2]; var_str[vi2] = (unsigned char)sf[b + 2]; if (is_pers && is_pers[vi2]) pers_dirty = 1; }
			if (op == E_SETATTRN) { r = st[b + 2]; rf = sf[b + 2]; }
			else if (vi2 >= 0) { r = vars[vi2]; rf = var_str[vi2]; }
		}
		n = b; st[n] = r; sf[n] = rf; n++; break; }
	case E_STORE: {               /* comprehension variable: 0 store variable / 1 local slot */
		int k = exprs[e++], slot = exprs[e++]; if (!n) return -1; n--;
		if (k == 1) { if (fr_base + slot < FR_MAX) { fr_v[fr_base + slot] = st[n]; fr_f[fr_base + slot] = (unsigned char)sf[n]; } }
		else if (slot >= 0 && slot < nvar) { vars[slot] = st[n]; var_str[slot] = (unsigned char)sf[n]; }
		break; }
	case E_ITER: {                /* [it, res, i]: the next element (i += 1), or jump past the loop */
		int off = exprs[e++]; if (n < 3) return -1;
		int it = st[n - 3], itf = sf[n - 3], i = st[n - 1];
		if (itf == VT_STR) {
			const char *t = S_(it);
			if (i >= (int)strlen(t)) { e += off; break; }
			st[n - 1] = i + 1; if (n < ES_MAX) { st[n] = rs_new(t + i, 1); sf[n] = VT_STR; n++; }
			break;
		}
		int step = itf == VT_DICT ? 2 : 1;
		if (!h_ok(it, itf) || itf == VT_OBJ || i * step >= H(it)->cnt) { e += off; break; }
		st[n - 1] = i + 1; if (n < ES_MAX) { st[n] = H(it)->v[i * step]; sf[n] = H(it)->f[i * step]; n++; }
		break; }
	case E_CAPPEND: if (n < 4) return -1; n--; h_push(st[n - 2], st[n], sf[n]); break;
	case E_CSET: {
		if (n < 5) return -1; int d = st[n - 4]; n -= 2;
		int i = h_find(d, 3, st[n], sf[n]);
		if (i >= 0) { hp[d].v[i + 1] = st[n + 1]; hp[d].f[i + 1] = (unsigned char)sf[n + 1]; } else { h_push(d, st[n], sf[n]); h_push(d, st[n + 1], sf[n + 1]); }
		break; }
	case E_CEND: if (n < 3) return -1; st[n - 3] = st[n - 2]; sf[n - 3] = sf[n - 2]; n -= 2; break;
	case E_AGG: {                 /* builtins over a list: 1 any 2 all 3 sum 4 sorted 5 next(it, d) 6 reversed 7 enumerate 8 zip 9 min 10 max 11 range(a, b, s) 12 sorted reverse */
		int k = exprs[e++];
		if (k == 11) {
			if (n < 3) return -1; int a = vi(st[n - 3], sf[n - 3]), b = vi(st[n - 2], sf[n - 2]), sp = vi(st[n - 1], sf[n - 1]); if (!sp) sp = 1;
			int cnt = sp > 0 ? (b > a ? (b - a + sp - 1) / sp : 0) : (a > b ? (a - b - sp - 1) / -sp : 0); if (cnt > 100000) cnt = 100000;
			int r = h_new(2, -1, cnt); for (int i = 0; i < cnt; i++) h_push(r, a + i * sp, 0);
			n -= 2; st[n - 1] = r; sf[n - 1] = VT_LIST; break;
		}
		if (k >= 13 && k <= 16) {     /* key= sorts: [[key, value], ...] -> values by key (stable); 15/16: written into the list below */
			int inplace = k >= 15, rev = k == 14 || k == 16; if (n < 1 + inplace) return -1;
			int p = st[n - 1], pf = sf[n - 1], cnt = pf == VT_LIST && h_ok(p, VT_LIST) ? H(p)->cnt : 0;
			HObj *l = cnt ? H(p) : NULL;
			for (int i = 1; i < cnt; i++) { int t = l->v[i]; unsigned char tf = l->f[i]; int j = i - 1;       /* insertion sort on the pairs */
				int tk = 0, tkf = 0; if (tf == VT_LIST && h_ok(t, VT_LIST) && H(t)->cnt) { tk = H(t)->v[0]; tkf = H(t)->f[0]; }
				while (j >= 0) {
					int q = l->v[j], qk = 0, qkf = 0; if (l->f[j] == VT_LIST && h_ok(q, VT_LIST) && H(q)->cnt) { qk = H(q)->v[0]; qkf = H(q)->f[0]; }
					if (!(rev ? v_lt(qk, qkf, tk, tkf) : v_lt(tk, tkf, qk, qkf))) break;
					l->v[j + 1] = l->v[j]; l->f[j + 1] = l->f[j]; j--; }
				l->v[j + 1] = t; l->f[j + 1] = tf; }
			if (inplace) {
				int d = st[n - 2], df = sf[n - 2];
				if (df == VT_LIST && h_ok(d, VT_LIST) && H(d)->cnt == cnt)
					for (int i = 0; i < cnt; i++) { int q = l->v[i]; if (l->f[i] == VT_LIST && h_ok(q, VT_LIST) && H(q)->cnt > 1) { H(d)->v[i] = H(q)->v[1]; H(d)->f[i] = H(q)->f[1]; } }
				n -= 1; st[n - 1] = 0; sf[n - 1] = 0; break;
			}
			for (int i = 0; i < cnt; i++) { int q = l->v[i]; if (l->f[i] == VT_LIST && h_ok(q, VT_LIST) && H(q)->cnt > 1) { l->v[i] = H(q)->v[1]; l->f[i] = H(q)->f[1]; } }
			break;
		}
		if (k == 5 || k == 8) {
			if (n < 2) return -1;
			int a = st[n - 2], af2 = sf[n - 2], b = st[n - 1], bf = sf[n - 1];
			if (k == 5) { int ok = (af2 == VT_LIST || af2 == VT_DICT) && h_ok(a, af2) && H(a)->cnt; n--; if (ok) { st[n - 1] = H(a)->v[0]; sf[n - 1] = H(a)->f[0]; } else { st[n - 1] = b; sf[n - 1] = bf; } break; }
			int la = h_ok(a, af2) && af2 == VT_LIST ? H(a)->cnt : 0, lb = h_ok(b, bf) && bf == VT_LIST ? H(b)->cnt : 0, m = la < lb ? la : lb;
			int r = h_new(2, -1, m); st[n] = r; sf[n] = VT_LIST; n++;          /* rooted while the pairs are made */
			for (int i = 0; i < m; i++) { int pr = h_new(2, -1, 2); h_push(pr, H(a)->v[i], H(a)->f[i]); h_push(pr, H(b)->v[i], H(b)->f[i]); h_push(r, pr, VT_LIST); }
			n -= 2; st[n - 1] = r; sf[n - 1] = VT_LIST; break;
		}
		if (!n) return -1;
		int l = st[n - 1], lf = sf[n - 1];
		if (lf == VT_STR && (k == 4 || k == 6 || k == 12)) {                 /* sorted("cba") / reversed: a list of characters */
			const char *t = S_(l); int r = h_new(2, -1, strlen(t)); st[n] = r; sf[n] = VT_LIST; n++;
			for (int i = 0; t[i]; i++) h_push(r, rs_new(t + i, 1), VT_STR);
			n--; l = r; lf = VT_LIST; st[n - 1] = r; sf[n - 1] = VT_LIST;
		}
		int ok = (lf == VT_LIST || lf == VT_DICT) && h_ok(l, lf), cnt = ok ? H(l)->cnt : 0, step = lf == VT_DICT ? 2 : 1;
		switch (k) {
		case 1: case 2: { int r = k == 2; for (int i = 0; i < cnt; i += step) if (truth(H(l)->v[i], H(l)->f[i]) == (k == 1)) { r = k == 1; break; } st[n - 1] = r; sf[n - 1] = 0; break; }
		case 3: { int isf = 0; float fs = 0; int is = 0; for (int i = 0; i < cnt; i += step) { if (H(l)->f[i] == VT_FLT) isf = 1; fs += vf(H(l)->v[i], H(l)->f[i]); is += H(l)->v[i]; } st[n - 1] = isf ? fv(fs) : is; sf[n - 1] = isf ? VT_FLT : 0; break; }
		case 4: case 12: case 6: { int rf3;
			int r = ok ? (lf == VT_DICT ? builtin(B_KEYS, l, VT_DICT, NULL, NULL, 0, &rf3) : h_copy(l, VT_LIST)) : h_new(2, -1, 0);
			int rf2; st[n - 1] = r; sf[n - 1] = VT_LIST;
			if (k != 6) builtin(B_SORT, r, VT_LIST, NULL, NULL, 0, &rf2);
			if (k != 4) builtin(B_REVERSE, r, VT_LIST, NULL, NULL, 0, &rf2);
			break; }
		case 7: {
			int r = h_new(2, -1, cnt); st[n] = r; sf[n] = VT_LIST; n++;
			for (int i = 0, j = 0; i < cnt; i += step, j++) { int pr = h_new(2, -1, 2); h_push(pr, j, 0); h_push(pr, H(l)->v[i], H(l)->f[i]); h_push(r, pr, VT_LIST); }
			n--; st[n - 1] = r; sf[n - 1] = VT_LIST; break; }
		case 9: case 10: {
			int bv = 0, bf = 0, have = 0;
			for (int i = 0; i < cnt; i += step) { int v = H(l)->v[i], f = H(l)->f[i]; if (!have || (k == 9 ? v_lt(v, f, bv, bf) : v_lt(bv, bf, v, f))) { bv = v; bf = f; have = 1; } }
			st[n - 1] = bv; sf[n - 1] = bf; break; }
		}
		break; }
	case E_INFOCUS: {             /* InputValue.Enable / Disable / Toggle (the prelude's action): 1 on, 0 off, 2 toggle */
		int how = exprs[e++]; if (!n) return -1; in_focus_how = how;
		int v = st[n - 1], f = sf[n - 1];
		int same = f == in_focus_f && v == in_focus && f == VT_OBJ;
		if (how == 1 || (how == 2 && !same)) { in_focus = v; in_focus_f = f; in_open_pending = 1; }
		else if (same) { in_focus = 0; in_focus_f = 0; }
		st[n - 1] = 0; sf[n - 1] = 0; break; }
	case E_MEASURE: {             /* renpy.render(<description>, w, h).get_size(): params..., w, h -> [w, h] (game px) */
		int sid = exprs[e++], sc = exprs[e++], np = exprs[e++];
		if (np < 0 || np > 16 || n < np + 2) return -1;
		float aw = vf(st[n - 2], sf[n - 2]), ah = vf(st[n - 1], sf[n - 1]), k = sc > 0 ? sc / 10000.0f : 1, w = 0, h = 0;
		for (int i = 0; i < np; i++) { int v = exprs[e + i], b = n - 2 - np + i; if (v >= 0 && v < nvar) { vars[v] = st[b]; var_str[v] = (unsigned char)sf[b]; } }
		e += np;
		s_measure_screen(sid, aw * k, ah * k, &w, &h);
		n -= np + 2;
		int r = h_new(2, -1, 2); h_push(r, (int)(w / k + 0.5f), 0); h_push(r, (int)(h / k + 0.5f), 0);
		st[n] = r; sf[n] = VT_LIST; n++; break; }
	case E_RUNACT: {              /* renpy.run(<screen actions>) from game code */
		int off = exprs[e++]; *pn = n; scr_run_actions_from_code(off);
		if (n < ES_MAX) { st[n] = 0; sf[n] = 0; n++; } break; }
	case E_JF: { int k = exprs[e++]; if (!n) return -1; n--; if (!truth(st[n], sf[n])) e += k; break; }    /* a if c else b */
	case E_JMP: e += 1 + exprs[e]; break;
	default: return -1;
	}
	*pn = n;
	return e;
}


/* binary operators on game objects: the left operand's __add__ / __sub__ / __lt__ ... (E_BIN codes); the right
   operand's reflected one for + - when the left has none. 1 when it ran (the result replaces both operands). */
static int py_dunder(int k, int *st, int *sf, int *pn) {
	static const char *const nm[17] = { 0, "__add__", "__sub__", "__mul__", "__truediv__", "__mod__", 0, 0,
		"__lt__", "__le__", "__gt__", "__ge__", 0, 0, "__floordiv__", 0, 0 };
	static const char *const rn[17] = { 0, "__radd__", "__rsub__", "__rmul__", 0, 0, 0, 0, "__gt__", "__ge__", "__lt__", "__le__" };
	static int sid[17], rsid[17], init;
	if (k < 0 || k >= 17 || !nm[k]) return 0;
	if (!init) { init = 1; for (int i = 0; i < 17; i++) { sid[i] = nm[i] ? sx_find(nm[i]) : -1; rsid[i] = rn[i] ? sx_find(rn[i]) : -1; } }
	int n = *pn;                              /* b is at st[n], a at st[n - 1] (b popped, still on the rooted stack) */
	int a = st[n - 1], af = sf[n - 1], b = st[n], bf = sf[n], m = -1, kind = 0, swap = 0;
	if (af == VT_OBJ && sid[k] >= 0 && h_ok(a, VT_OBJ)) m = find_method(H(a)->cls, sid[k], &kind);
	if (m < 0 && bf == VT_OBJ && rsid[k] >= 0 && h_ok(b, VT_OBJ)) { m = find_method(H(b)->cls, rsid[k], &kind); swap = 1; }
	if (m < 0) return 0;
	int av[2]; unsigned char avf[2];
	av[0] = swap ? b : a; avf[0] = (unsigned char)(swap ? bf : af); av[1] = swap ? a : b; avf[1] = (unsigned char)(swap ? af : bf);
	*pn = n + 1;                              /* both stay rooted while the method runs */
	int rf = 0, r = call_sub(m, av, avf, 2, &rf);
	*pn = n; st[n - 1] = r; sf[n - 1] = rf;
	return 1;
}

/* a game method by name from C (screen inputs: get_text / set_text / enter); 0 when the object has none */
static int py_mcall(int obj, int objf, const char *name, int *cache, const int *av, const unsigned char *af, int na, int *rf) {
	*rf = 0;
	if (objf != VT_OBJ || !h_ok(obj, VT_OBJ) || na > 6) return 0;
	if (*cache == -2) *cache = sx_find(name);
	if (*cache < 0) return 0;
	int kind = 0, m = find_method(H(obj)->cls, *cache, &kind); if (m < 0) return 0;
	int a[8]; unsigned char f[8]; a[0] = obj; f[0] = VT_OBJ;
	for (int i = 0; i < na; i++) { a[i + 1] = av[i]; f[i + 1] = af[i]; }
	return call_sub(m, a, f, na + 1, rf);
}
static int py_has_method(int obj, int objf, const char *name, int *cache) {
	if (objf != VT_OBJ || !h_ok(obj, VT_OBJ)) return 0;
	if (*cache == -2) *cache = sx_find(name);
	return *cache >= 0 && find_method(H(obj)->cls, *cache, NULL) >= 0;
}

/* ---- load-time setup: class attribute holders, heap limits */
static void py_class_attrs(void) {     /* class attribute holders, fresh (Cls.count = 0 again for a new game) */
	for (int c = 0; c < ncls; c++) {
		clss[c].obj = h_new(6, c, clss[c].na * 2);
		for (int j = 0; j < clss[c].na; j++) { eval(clss[c].a[j * 2 + 1]); h_push(clss[c].obj, clss[c].a[j * 2], VT_STR); h_push(clss[c].obj, expr_id, expr_str); }
	}
}
static void py_setup(unsigned heap_kb) {
	hp_limit = heap_kb > 40000 ? 2u << 20 : 512u << 10;      /* 64 MB models: 2 MB of objects; PSP-1000: 512 KB */
	if (!hp) h_new(2, -1, 0);
	py_class_attrs();
	if (nsub || ncls) lr_printf("py", "subs=%d classes=%d heap_limit_kb=%u init=%d", nsub, ncls, hp_limit >> 10, init_sub);
}
static void py_run_init(void) {      /* object-valued defaults / defines (converter's init subroutine) */
	if (init_sub < 0) return;
	py_class_attrs();
	int rf; unsigned t0 = now_us(); call_sub(init_sub, NULL, NULL, 0, &rf);
	lr_printf("py", "init: %u us, %d objects %u KB", now_us() - t0, hp_count, hp_bytes >> 10);
}
