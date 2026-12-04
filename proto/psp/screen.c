/* PSPURP Ren'Py player: screen-language subset (screens.bin from proto/screens.py). MIT.
 * #included by vn.c (shares its statics: eval, vars, str, files, textures, fonts, states).
 *
 * Gamepad model (as Ren'Py's): every button / imagebutton / textbutton / hotspot with an action is a focus rect.
 * D-pad moves to the nearest focusable in that direction (geometric), L / R step through all of them in reading
 * order, Cross activates, Circle runs the screen's cancel key (game_menu / K_ESCAPE) if it binds one, Start opens
 * the built-in menu. Focus is drawn as a white frame (plus the screen's own hover images / colours). */

enum { T_FIXED = 1, T_VBOX, T_HBOX, T_GRID, T_FRAME, T_TEXT, T_TEXTBUTTON, T_IMAGEBUTTON, T_BUTTON, T_IMAGE, T_NULL,
       T_IMAGEMAP, T_HOTSPOT, T_TIMER, T_KEY, T_BAR };
enum { A_NULL, A_JUMP, A_JUMPX, A_CALL, A_RETURN, A_SETVAR, A_TOGGLE, A_SHOW, A_HIDE, A_TOGGLESCREEN, A_IF, A_PLAY,
       A_STOP, A_START, A_SHOWMENU, A_MAINMENU, A_QUIT };
#define SF_MODAL 1
#define SF_OK 2
#define SF_FOCUS 4
#define S_NONE (-0x7fffffff)
#define S_FRAC 0x10000000
/* field order = FIELDS in screens.py */
typedef struct {
	int type, cond, kid0, nkids, xpos, ypos, xanchor, yanchor, xoff, yoff, w, h, xmax, ymax, xmin, ymin, xfill, yfill,
	    spacing, cols, padx, pady, text, font, color, hcolor, scolor, icolor, idle, hover, sidle, shover, insens, bg, hbg,
	    action, sensitive, selected, hx, hy, hw, hh, timer, repeat, key, bval, brange, bdelay, bold, flags;
} SNode;
typedef struct { int name, root, flags, tag, ndef, *def; } SDef;

static int nscr, nsnode, nsact, scr_mm_var = -1, scr_ret_var = -1, scr_mm = -1;
static SDef *sdefs; static SNode *snodes; static int *sact;
static unsigned *s_timer_t0;     /* per node: when its timer (re)started */

#define MAXSS 8
typedef struct { int scr, call; unsigned t0; } SShown;
static SShown sshown[MAXSS]; static int nsshown;
static int scr_resume_pc = -1, scr_focus = -1, scr_title_on, scr_auto_n;
/* focusables of the current layout pass */
#define MAXFOC 96
typedef struct { int node, imap; float x, y, w, h; } SFoc;
static SFoc sfoc[MAXFOC]; static int nsfoc;
static int scr_keys_block;       /* buttons swallowed by `key ... action NullAction()` of shown screens */

static void open_slots(int saving, int back);
static void open_prefs(int back);
static void begin_game(void);
static void open_title(void);
static void open_sys(void);

static void scr_load(void) {
	char path[320]; int len;
	data_path("screens.bin", path, sizeof path);
	unsigned char *b = slurp(path, &len);
	if (!b) return;
	int *w = (int *)(b + 4);
	if (memcmp(b, "RSC1", 4) || w[3] != (int)(sizeof(SNode) / 4)) { lr_printf("warn", "screens.bin: bad format"); free(b); return; }
	nscr = w[0]; nsnode = w[1]; nsact = w[2]; scr_mm_var = w[4]; scr_ret_var = w[5]; scr_mm = w[6];
	int *p = w + 7;
	sdefs = calloc(nscr + 1, sizeof(SDef));
	for (int i = 0; i < nscr; i++) {
		SDef *d = &sdefs[i]; d->name = *p++; d->root = *p++; d->flags = *p++; d->tag = *p++; d->ndef = *p++;
		d->def = malloc(d->ndef * 8 + 4); memcpy(d->def, p, d->ndef * 8); p += d->ndef * 2;
	}
	snodes = malloc(nsnode * sizeof(SNode) + 4); memcpy(snodes, p, nsnode * sizeof(SNode)); p += nsnode * sizeof(SNode) / 4;
	sact = malloc(nsact * 4 + 4); memcpy(sact, p, nsact * 4);
	s_timer_t0 = calloc(nsnode + 1, 4);
	free(b);
	{	/* dev aid: <game>/start.txt = label name the game starts at (screen tests) */
		char p2[320]; int l; snprintf(p2, sizeof p2, "%s/start.txt", game_dir); char *t = (char *)slurp(p2, &l);
		if (t) {
			char *e = t; while (*e && *e != '\n' && *e != '\r' && *e != ' ') e++; *e = 0;
			for (int i = 0; i < nlabel; i++) if (!strcmp(str[label_name[i]], t)) { start_pc = label_pc[i]; lr_printf("note", "start.txt: starting at %s", t); }
			free(t);
		}
	}
	lr_printf("screens", "screens=%d nodes=%d actions=%d main_menu=%s", nscr, nsnode, nsact, scr_mm >= 0 ? "game" : "built-in");
}

/* ---- shown screens */
static int scr_find(int id) { for (int i = 0; i < nsshown; i++) if (sshown[i].scr == id) return i; return -1; }
static void scr_hide(int id) {
	int i = scr_find(id);
	if (i < 0) return;
	memmove(&sshown[i], &sshown[i + 1], (nsshown - i - 1) * sizeof(SShown)); nsshown--;
	scr_focus = -1;
}
static void reset_timers(int n) {
	if (n < 0 || n >= nsnode) return;
	s_timer_t0[n] = now_ms();
	for (int k = 0; k < snodes[n].nkids; k++) reset_timers(snodes[n].kid0 + k);
}
/* pairs: (var, value, is_str) already evaluated */
static void scr_show(int id, int call, const int *pv, int np) {
	if (id < 0 || id >= nscr || sdefs[id].root < 0) return;
	SDef *d = &sdefs[id];
	if (d->tag >= 0) for (int i = nsshown - 1; i >= 0; i--) if (sshown[i].scr != id && sdefs[sshown[i].scr].tag == d->tag) scr_hide(sshown[i].scr);
	scr_hide(id);
	if (nsshown >= MAXSS) scr_hide(sshown[0].scr);
	for (int i = 0; i < d->ndef; i++) { int v = d->def[i * 2]; if (v < nvar) { vars[v] = eval(d->def[i * 2 + 1]); var_str[v] = expr_str; } }
	for (int i = 0; i < np; i++) { int v = pv[i * 3]; if (v < nvar) { vars[v] = pv[i * 3 + 1]; var_str[v] = pv[i * 3 + 2]; } }
	sshown[nsshown].scr = id; sshown[nsshown].call = call; sshown[nsshown].t0 = now_ms(); nsshown++;
	reset_timers(d->root);
	scr_focus = -1;
	lr_printf("screen", "show %s%s", str[d->name], call ? " (call)" : "");
}
static void scr_reset(void) {
	nsshown = 0; scr_focus = -1; scr_title_on = 0; scr_resume_pc = -1;
	if (scr_mm_var >= 0 && scr_mm_var < nvar) vars[scr_mm_var] = 0;
}
static void scr_eval_pairs(const int *c, int n, int *pv) {
	for (int i = 0; i < n; i++) { pv[i * 3] = c[i * 2]; pv[i * 3 + 1] = eval(c[i * 2 + 1]); pv[i * 3 + 2] = expr_str; }
}
/* OP_SCREEN mode id n (var expr)*n; returns 1 when the interpreter must wait (call screen) */
static int scr_op(const int *c) {
	int mode = c[1], id = c[2], n = c[3], pv[3 * 32];
	if (n > 32) n = 32;
	if (mode == 2) { scr_hide(id); return 0; }
	if (id < 0 || id >= nscr || sdefs[id].root < 0) { if (mode == 1) lr_printf("warn", "call screen %d: not available, skipped", id); return 0; }
	scr_eval_pairs(&c[4], n, pv);
	scr_show(id, mode == 1, pv, n);
	if (mode != 1) return 0;
	scr_resume_pc = pc + 4 + 2 * c[3]; interact_pc = pc; interaction();
	set_state(ST_SCREEN);
	return 1;
}
static void scr_title(void) {        /* called by open_title: the game's own main menu screen, when usable */
	scr_reset();
	if (scr_mm < 0) return;
	if (scr_mm_var >= 0 && scr_mm_var < nvar) vars[scr_mm_var] = 1;
	scr_show(scr_mm, 0, NULL, 0); scr_title_on = 1;
}

/* ---- values */
static float sv(int v, float full, float dflt) {
	if (v == S_NONE) return dflt;
	if (v > S_FRAC / 2) return (v - S_FRAC) / 10000.f * full;
	return (float)v;
}
static int s_cond(const SNode *n) { return n->cond < 0 || eval(n->cond); }
static int s_focusable(const SNode *n) {
	return (n->type == T_TEXTBUTTON || n->type == T_IMAGEBUTTON || n->type == T_BUTTON || n->type == T_HOTSPOT) && n->action > 0;
}
static int s_sensitive(const SNode *n) { return n->sensitive < 0 || eval(n->sensitive); }
static int s_selected(const SNode *n) {
	if (n->selected >= 0) return eval(n->selected) != 0;
	if (n->action <= 0 || sact[n->action] < 1) return 0;
	const int *a = &sact[n->action + 1];
	if (a[0] == A_SETVAR && a[1] < nvar) { int v = eval(a[2]), s = expr_str; return s && var_str[a[1]] ? !strcmp(str[v < nstr ? v : nstr], str[vars[a[1]] < nstr ? vars[a[1]] : nstr]) : vars[a[1]] == v && var_str[a[1]] == s; }
	if (a[0] == A_TOGGLE && a[1] < nvar) return vars[a[1]] != 0;
	return 0;
}
static int s_file_ok(int f) { return f >= 0 && f < nfile; }

/* image file drawn into a rect (logical size ow x oh mapped onto w x h; cropped layers keep their offset) */
static void s_draw_file(int f, float x, float y, float w, float h, unsigned color) {
	f = ent_file(f);
	if (!s_file_ok(f)) return;
	FileRec *fr = &files[f];
	if (fr->kind == 1) { fill_rect(x, y, w, h, (fr->color & 0xFFFFFF) | ((((fr->color >> 24) * (color >> 24)) / 255) << 24)); return; }
	if (fr->kind == 5 || fr->kind == 6) {            /* movie / frame loop in a screen (main-menu movies) */
		if (fr->ow) draw_movie_file(f, x, y, w / fr->ow, color, 0);
		return;
	}
	if (fr->kind != 0) return;
	Tex *tx = get_tex(f);
	if (!tx || !fr->ow || !fr->oh) return;
	float sx = w / fr->ow, sy = h / fr->oh, ex = tx->extra / 1000.f;
	int fmt = tx->fmt ? GU_PSM_4444 : GU_PSM_5650;
	for (int i = 0; i < tx->ntiles; i++) {
		Tile *t = &tx->tl[i];
		blit(t->px, fmt, t->w, t->h, t->stride, x + (fr->ox + t->x * ex) * sx, y + (fr->oy + t->y * ex) * sy, t->w * ex * sx, t->h * ex * sy, color, 1);
	}
}
static void s_frame(float x, float y, float w, float h, unsigned c, int t) {
	fill_rect(x - t, y - t, w + 2 * t, t, c); fill_rect(x - t, y + h, w + 2 * t, t, c);
	fill_rect(x - t, y, t, h, c); fill_rect(x + w, y, t, h, c);
}
static const char *s_text(const SNode *n) { return n->text >= 0 ? xs(n->text) : ""; }
static float s_pad(int v, float d) { return v == S_NONE ? d : sv(v, 0, d); }

static void s_measure(int ni, float aw, float ah, float *ow, float *oh);
static void s_kids_extent(const SNode *n, float aw, float ah, float *w, float *h) {
	*w = *h = 0;
	for (int k = 0; k < n->nkids; k++) {
		SNode *c = &snodes[n->kid0 + k];
		if (!s_cond(c)) continue;
		float cw, ch; s_measure(n->kid0 + k, aw, ah, &cw, &ch);
		float x = sv(c->xpos, aw, 0) - sv(c->xanchor, cw, 0) + sv(c->xoff, aw, 0), y = sv(c->ypos, ah, 0) - sv(c->yanchor, ch, 0) + sv(c->yoff, ah, 0);
		if (x + cw > *w) *w = x + cw;
		if (y + ch > *h) *h = y + ch;
	}
}
static void s_measure(int ni, float aw, float ah, float *ow, float *oh) {
	SNode *n = &snodes[ni];
	float w = 0, h = 0, sp = n->spacing == S_NONE ? 2 : sv(n->spacing, 0, 2);
	float maxw = n->xmax != S_NONE ? sv(n->xmax, aw, aw) : aw;
	switch (n->type) {
	case T_TEXT: case T_TEXTBUTTON: {
		float px = n->type == T_TEXTBUTTON ? s_pad(n->padx, 4) : 0, py = n->type == T_TEXTBUTTON ? s_pad(n->pady, 1) : 0;
		const char *a[MAXLINES], *b[MAXLINES]; const char *t = s_text(n); int fi = n->font ? FN : FU;
		int nl = wrap(fi, t, (int)(maxw - 2 * px) > 8 ? (int)(maxw - 2 * px) : 8, a, b);
		for (int i = 0; i < nl; i++) { int lw = text_w(&fonts[fi], a[i], b[i]); if (lw > w) w = lw; }
		h = (nl ? nl : 1) * fonts[fi].lineh; w += 2 * px; h += 2 * py;
		if (n->type == T_TEXTBUTTON && n->bg >= 0 && s_file_ok(n->bg) && files[n->bg].kind == 0) { if (files[n->bg].ow > w) w = files[n->bg].ow; if (files[n->bg].oh > h) h = files[n->bg].oh; }
		break; }
	case T_IMAGE: case T_IMAGEBUTTON: case T_IMAGEMAP: {
		int f = s_file_ok(n->idle) ? n->idle : n->hover;
		if (s_file_ok(f) && files[f].kind == 0) { w = files[f].ow; h = files[f].oh; }
		else if (s_file_ok(f)) { w = aw; h = ah; }
		break; }
	case T_HOTSPOT: w = n->hw; h = n->hh; break;
	case T_BAR: w = maxw; h = 6; break;
	case T_VBOX: case T_HBOX: {
		int first = 1;
		for (int k = 0; k < n->nkids; k++) {
			if (!s_cond(&snodes[n->kid0 + k]) || snodes[n->kid0 + k].type == T_TIMER || snodes[n->kid0 + k].type == T_KEY) continue;
			float cw, ch; s_measure(n->kid0 + k, aw, ah, &cw, &ch);
			if (n->type == T_VBOX) { h += ch + (first ? 0 : sp); if (cw > w) w = cw; }
			else { w += cw + (first ? 0 : sp); if (ch > h) h = ch; }
			first = 0;
		}
		break; }
	case T_GRID: {
		int cols = n->cols > 0 ? n->cols : 1, cnt = 0; float cw = 0, chh = 0;
		for (int k = 0; k < n->nkids; k++) { if (!s_cond(&snodes[n->kid0 + k])) continue; float a2, b2; s_measure(n->kid0 + k, aw, ah, &a2, &b2); if (a2 > cw) cw = a2; if (b2 > chh) chh = b2; cnt++; }
		int rows = (cnt + cols - 1) / cols;
		w = cols * cw + (cols - 1) * sp; h = rows * chh + (rows > 0 ? rows - 1 : 0) * sp;
		break; }
	case T_FRAME: case T_BUTTON: {
		float px = s_pad(n->padx, n->type == T_FRAME ? 6 : 2), py = s_pad(n->pady, n->type == T_FRAME ? 6 : 2);
		s_kids_extent(n, aw - 2 * px, ah - 2 * py, &w, &h); w += 2 * px; h += 2 * py;
		if (n->type == T_BUTTON && n->bg >= 0 && s_file_ok(n->bg) && files[n->bg].kind == 0) { if (files[n->bg].ow > w) w = files[n->bg].ow; if (files[n->bg].oh > h) h = files[n->bg].oh; }
		break; }
	case T_FIXED: w = aw; h = ah; break;
	default: break;
	}
	if (n->w != S_NONE) w = sv(n->w, aw, w);
	if (n->h != S_NONE) h = sv(n->h, ah, h);
	if (n->xfill) w = aw;
	if (n->yfill) h = ah;
	if (n->xmin != S_NONE && w < sv(n->xmin, aw, 0)) w = sv(n->xmin, aw, 0);
	if (n->ymin != S_NONE && h < sv(n->ymin, ah, 0)) h = sv(n->ymin, ah, 0);
	if (n->type != T_TEXT && n->type != T_TEXTBUTTON && n->xmax != S_NONE && w > maxw) w = maxw;
	if (n->ymax != S_NONE && h > sv(n->ymax, ah, h)) h = sv(n->ymax, ah, h);
	*ow = w; *oh = h;
}

static int s_draw_on;            /* 0: layout/collect pass, 1: draw pass */
static unsigned s_now, s_t0;
static int s_imap = -1; static float s_imx, s_imy;
static int s_fire = -1;          /* timer action that came due in this pass */

static void s_lay(int ni, float ax, float ay, float aw, float ah);
static void s_lay_kids_fixed(const SNode *n, float x, float y, float w, float h) {
	for (int k = 0; k < n->nkids; k++) s_lay(n->kid0 + k, x, y, w, h);
}
static void s_text_draw(const SNode *n, float x, float y, float w, float px, float py, unsigned col) {
	const char *a[MAXLINES], *b[MAXLINES]; const char *t = s_text(n); int fi = n->font ? FN : FU;
	float maxw = (n->xmax != S_NONE ? sv(n->xmax, w, w) : w) - 2 * px;
	if (maxw < w - 2 * px) maxw = w - 2 * px;
	int nl = wrap(fi, t, maxw > 8 ? (int)maxw : 8, a, b);
	for (int i = 0; i < nl; i++) draw_text(fi, x + px, y + py + i * fonts[fi].lineh, a[i], b[i], col, 1);
}

static void s_lay(int ni, float ax, float ay, float aw, float ah) {
	SNode *n = &snodes[ni];
	if (!s_cond(n)) { if (n->type == T_TIMER) s_timer_t0[ni] = s_now; return; }
	float w, h; s_measure(ni, aw, ah, &w, &h);
	float x, y;
	if (n->type == T_HOTSPOT) { x = s_imx + n->hx; y = s_imy + n->hy; }
	else {
		x = ax + sv(n->xpos, aw, 0) - sv(n->xanchor, w, 0) + sv(n->xoff, aw, 0);
		y = ay + sv(n->ypos, ah, 0) - sv(n->yanchor, h, 0) + sv(n->yoff, ah, 0);
	}
	int foc = s_focusable(n), sens = foc ? s_sensitive(n) : 1;
	if (!s_draw_on) {
		if (foc && sens && nsfoc < MAXFOC) { SFoc *f = &sfoc[nsfoc++]; f->node = ni; f->imap = s_imap; f->x = x; f->y = y; f->w = w; f->h = h; }
		if (n->type == T_TIMER && n->timer >= 0 && s_fire < 0) {
			int ms = eval(n->timer);
			if (s_timer_t0[ni] < s_t0) s_timer_t0[ni] = s_t0;
			if (s_now - s_timer_t0[ni] >= (unsigned)(ms > 0 ? ms : 0)) { s_fire = n->action; s_timer_t0[ni] = n->repeat ? s_now : 0xFFFFFFFFu; }
		}
	}
	int focused = foc && ni == scr_focus && s_draw_on;
	int sel = (foc || n->selected >= 0) && s_draw_on ? s_selected(n) : 0;
	switch (n->type) {
	case T_IMAGE:
		if (s_draw_on) s_draw_file(n->idle, x, y, w, h, 0xFFFFFFFF);
		break;
	case T_IMAGEBUTTON: case T_IMAGEMAP: {
		if (s_draw_on) {
			int f = n->idle;
			if (!sens && s_file_ok(n->insens)) f = n->insens;
			else if (n->type == T_IMAGEBUTTON && focused) f = sel && s_file_ok(n->shover) ? n->shover : s_file_ok(n->hover) ? n->hover : f;
			else if (sel && s_file_ok(n->sidle)) f = n->sidle;
			s_draw_file(f, x, y, w, h, sens || s_file_ok(n->insens) ? 0xFFFFFFFF : 0x90FFFFFF);
		}
		if (n->type == T_IMAGEMAP) {
			int save = s_imap; float sx = s_imx, sy = s_imy;
			s_imap = ni; s_imx = x; s_imy = y;
			s_lay_kids_fixed(n, x, y, w, h);
			s_imap = save; s_imx = sx; s_imy = sy;
		}
		break; }
	case T_HOTSPOT:
		if (s_draw_on && s_imap >= 0) {
			SNode *m = &snodes[s_imap];
			int f = focused ? (sel && s_file_ok(m->shover) ? m->shover : m->hover) : sel ? m->sidle : -1;
			if (!sens && s_file_ok(m->insens)) f = m->insens;
			if (s_file_ok(f)) {
				float mw, mh; s_measure(s_imap, SCR_W, SCR_H, &mw, &mh);
				sceGuScissor((int)x, (int)y, (int)w, (int)h);
				s_draw_file(f, s_imx, s_imy, mw, mh, 0xFFFFFFFF);
				sceGuScissor(0, 0, SCR_W, SCR_H);
			}
		}
		break;
	case T_TEXT:
		if (s_draw_on) s_text_draw(n, x, y, w, 0, 0, n->color ? (unsigned)n->color : 0xFFFFFFFF);
		break;
	case T_TEXTBUTTON: case T_BUTTON: case T_FRAME: {
		if (s_draw_on) {
			int bg = focused && n->hbg >= 0 ? n->hbg : n->bg;
			if (s_file_ok(bg)) s_draw_file(bg, x, y, w, h, 0xFFFFFFFF);
			else if (n->type == T_FRAME) fill_rect(x, y, w, h, 0xB0100C0C);
			if (focused && n->type != T_FRAME && !(n->hcolor && n->hcolor != n->color) && n->hbg < 0) fill_rect(x, y, w, h, 0x50FFFFFF);
		}
		if (n->type == T_TEXTBUTTON) {
			if (s_draw_on) {
				unsigned col = n->color ? (unsigned)n->color : 0xFFD8D8D8;
				if (!sens) col = n->icolor ? (unsigned)n->icolor : 0x80A0A0A0;
				else if (focused) col = n->hcolor ? (unsigned)n->hcolor : 0xFFFFFFFF;
				else if (sel && n->scolor) col = n->scolor;
				s_text_draw(n, x, y, w, s_pad(n->padx, 4), s_pad(n->pady, 1), col | 0xFF000000);
			}
		} else {
			float px = s_pad(n->padx, n->type == T_FRAME ? 6 : 2), py = s_pad(n->pady, n->type == T_FRAME ? 6 : 2);
			s_lay_kids_fixed(n, x + px, y + py, w - 2 * px, h - 2 * py);
		}
		break; }
	case T_FIXED: s_lay_kids_fixed(n, x, y, w, h); break;
	case T_VBOX: case T_HBOX: {
		float sp = n->spacing == S_NONE ? 2 : sv(n->spacing, 0, 2), c = n->type == T_VBOX ? y : x;
		for (int k = 0; k < n->nkids; k++) {
			SNode *kn = &snodes[n->kid0 + k];
			if (!s_cond(kn)) continue;
			if (kn->type == T_TIMER || kn->type == T_KEY) { s_lay(n->kid0 + k, x, y, w, h); continue; }
			float cw, ch; s_measure(n->kid0 + k, w, h, &cw, &ch);
			if (n->type == T_VBOX) { s_lay(n->kid0 + k, x, c, w, ch); c += ch + sp; }
			else { s_lay(n->kid0 + k, c, y, cw, h); c += cw + sp; }
		}
		break; }
	case T_GRID: {
		int cols = n->cols > 0 ? n->cols : 1, i = 0; float sp = n->spacing == S_NONE ? 2 : sv(n->spacing, 0, 2), cw = 0, chh = 0;
		for (int k = 0; k < n->nkids; k++) { if (!s_cond(&snodes[n->kid0 + k])) continue; float a2, b2; s_measure(n->kid0 + k, w, h, &a2, &b2); if (a2 > cw) cw = a2; if (b2 > chh) chh = b2; }
		for (int k = 0; k < n->nkids; k++) {
			if (!s_cond(&snodes[n->kid0 + k])) continue;
			s_lay(n->kid0 + k, x + (i % cols) * (cw + sp), y + (i / cols) * (chh + sp), cw, chh); i++;
		}
		break; }
	case T_BAR:
		if (s_draw_on && n->bval >= 0) {
			float v = (float)eval(n->bval), r = n->brange >= 0 ? (float)eval(n->brange) : 1;
			if (n->bdelay >= 0) {
				float d = (float)eval(n->bdelay), o = n->bold >= 0 ? (float)eval(n->bold) : v, t = (float)(s_now - s_t0);
				if (d > 0 && t < d) v = o + (v - o) * t / d;
			}
			float fr = r > 0 ? v / r : 0; if (fr < 0) fr = 0; if (fr > 1) fr = 1;
			fill_rect(x, y, w, h, 0x80202020);
			fill_rect(x, y, w * fr, h, n->color ? (unsigned)n->color | 0xFF000000 : 0xFFE0E0E0);
		}
		break;
	default: break;
	}
	if (focused) { s_frame(x - 2, y - 2, w + 4, h + 4, 0xC0000000, 1); s_frame(x, y, w, h, 0xFF30D8FF, 2); }   /* amber ring, dark edge */
}

/* layout of every shown screen (bottom to top); a modal screen hides the focus of the ones below it */
static void scr_pass(int draw) {
	s_draw_on = draw; s_now = now_ms();
	if (!draw) { nsfoc = 0; s_fire = -1; scr_keys_block = 0; }
	for (int i = 0; i < nsshown; i++) {
		SDef *d = &sdefs[sshown[i].scr];
		if (!draw && (d->flags & SF_MODAL)) nsfoc = 0;
		s_t0 = sshown[i].t0; s_imap = -1;
		s_lay(d->root, gx, gy, gw, gh);
	}
}
static void scr_draw(void) {
	if (!nsshown || (debug_flags & 2048)) return;
	scr_pass(1);
}

/* ---- actions: Ren'Py evaluates an action list's arguments when the screen is shown/rendered, so values (and If
 * branches) are resolved first, then the actions run in order; a control transfer ends the list */
typedef struct { int type, a, b, c; int val, isstr; int pv[3 * 16], np; } SRun;
static int s_flat(int off, SRun *out, int n, int max) {
	if (off <= 0 || off >= nsact) return n;
	int cnt = sact[off];
	for (int i = 0; i < cnt && n < max; i++) {
		const int *a = &sact[off + 1 + i * 4];
		if (a[0] == A_IF) { n = s_flat(eval(a[1]) ? a[2] : a[3], out, n, max); continue; }
		SRun *r = &out[n++]; memset(r, 0, sizeof *r);
		r->type = a[0]; r->a = a[1]; r->b = a[2]; r->c = a[3];
		if (a[0] == A_SETVAR || a[0] == A_JUMPX) { r->val = eval(a[0] == A_SETVAR ? a[2] : a[1]); r->isstr = expr_str; }
		if (a[0] == A_RETURN) { r->val = eval(a[1]); r->isstr = expr_str; }
		if (a[0] == A_SHOW && a[2] > 0 && a[2] < nsact) { int np = sact[a[2]]; if (np > 16) np = 16; scr_eval_pairs(&sact[a[2] + 1], np, r->pv); r->np = np; }
	}
	return n;
}
static int label_by_name(const char *nm) {
	for (int i = 0; i < nlabel; i++) if (!strcmp(str[label_name[i]], nm)) return label_pc[i];
	return -1;
}
static void s_leave_call(void) {      /* the interaction ends: called screens go away */
	for (int i = nsshown - 1; i >= 0; i--) if (sshown[i].call) scr_hide(sshown[i].scr);
}
static void s_goto(int target) {
	if (target < 0) { lr_printf("warn", "screen action: unknown label"); return; }
	if (state == ST_TITLE) { int keep = start_pc; start_pc = target; begin_game(); start_pc = keep; return; }
	s_leave_call();
	pc = target; set_state(ST_RUN); run();
}
static void scr_run_actions(int off) {
	static SRun r[24];
	int n = s_flat(off, r, 0, 24);
	for (int i = 0; i < n; i++) {
		SRun *a = &r[i];
		switch (a->type) {
		case A_SETVAR: if (a->a < nvar) { vars[a->a] = a->val; var_str[a->a] = a->isstr; } break;
		case A_TOGGLE: if (a->a < nvar) { vars[a->a] = !vars[a->a]; var_str[a->a] = 0; } break;
		case A_SHOW: scr_show(a->a, 0, a->pv, a->np); break;
		case A_HIDE: scr_hide(a->a); break;
		case A_TOGGLESCREEN: if (scr_find(a->a) >= 0) scr_hide(a->a); else scr_show(a->a, 0, NULL, 0); break;
		case A_PLAY:
			if (a->a == 0) music_request(VN_PLAY, &a->b, 1, 0, 0, 1);
			else if (a->a != 2) sound_play(a->a == 1 ? 0 : a->a == 3 ? 1 : 2, a->b, 0);
			break;
		case A_STOP:
			if (a->a == 0) music_request(VN_STOP, NULL, 0, 0, 300, 0);
			else if (a->a != 2) vn_clip_stop(a->a == 1 ? 0 : a->a == 3 ? 1 : 2);
			break;
		case A_JUMP: lr_printf("screen", "jump %d", a->a); s_goto(a->a); return;
		case A_JUMPX: s_goto(a->isstr ? label_by_name(str[a->val < nstr ? a->val : nstr]) : -1); return;
		case A_CALL: {
			int back = state == ST_SCREEN ? scr_resume_pc : pc;
			if (a->a < 0) return;
			s_leave_call(); if (sp < 64) stack[sp++] = back;
			pc = a->a; set_state(ST_RUN); run(); return; }
		case A_RETURN:
			if (state != ST_SCREEN) break;
			if (scr_ret_var >= 0 && scr_ret_var < nvar) { vars[scr_ret_var] = a->val; var_str[scr_ret_var] = a->isstr; }
			lr_printf("screen", "return %d", a->val);
			s_leave_call(); pc = scr_resume_pc; set_state(ST_RUN); run(); return;
		case A_START: {
			int keep = start_pc; if (a->a >= 0) start_pc = a->a;
			scr_reset(); begin_game(); start_pc = keep; return; }
		case A_SHOWMENU:
			if (a->a == 1) open_slots(1, state);
			else if (a->a == 2) open_slots(0, state);
			else if (a->a == 3) open_prefs(state);
			else { back_state = state; hist_scroll = 0; set_state(ST_HISTORY); }
			return;
		case A_MAINMENU: open_title(); return;
		case A_QUIT: exit_requested = 1; return;
		default: break;
		}
	}
}

/* ---- focus navigation */
static int s_foc_index(void) { for (int i = 0; i < nsfoc; i++) if (sfoc[i].node == scr_focus) return i; return -1; }
static void s_move(int dx, int dy) {
	int cur = s_foc_index();
	if (cur < 0) { if (nsfoc) scr_focus = sfoc[0].node; return; }
	float cx = sfoc[cur].x + sfoc[cur].w / 2, cy = sfoc[cur].y + sfoc[cur].h / 2, best = 1e9f; int bi = -1;
	for (int i = 0; i < nsfoc; i++) {
		if (i == cur) continue;
		float ox = sfoc[i].x + sfoc[i].w / 2 - cx, oy = sfoc[i].y + sfoc[i].h / 2 - cy;
		float along = dx ? ox * dx : oy * dy, across = dx ? oy : ox;
		if (along <= 1) continue;
		float d = along + 2.5f * (across < 0 ? -across : across);
		if (d < best) { best = d; bi = i; }
	}
	if (bi >= 0) scr_focus = sfoc[bi].node;
}

/* per frame, before the state machine: timers, swallowed keys, focus input for called screens / the game's
 * main menu. Returns 1 when it handled the frame. */
static int scr_input(void) {
	if (state == ST_SCREEN) {           /* the called screen went away (hidden by an action): continue the script */
		int any = 0; for (int i = 0; i < nsshown; i++) any |= sshown[i].call;
		if (!any) { pc = scr_resume_pc; set_state(ST_RUN); run(); return 1; }
	}
	if (!nsshown) return 0;
	int in_game = state == ST_SAY || state == ST_PAUSE || state == ST_TRANS || state == ST_RUN || state == ST_MENU || state == ST_SCREEN;
	int titled = state == ST_TITLE && scr_title_on;
	if (!in_game && !titled) return 0;
	scr_pass(0);
	if (s_fire > 0) { lr_printf("screen", "timer fired"); scr_run_actions(s_fire); return 1; }
	/* `key` statements: run their action (focus keys only when nothing is focusable) */
	for (int i = nsshown - 1; i >= 0; i--) {
		SDef *d = &sdefs[sshown[i].scr];
		int stack_[64], top = 0; stack_[top++] = d->root;
		while (top) {
			int ni = stack_[--top]; SNode *n = &snodes[ni];
			if (!s_cond(n)) continue;
			if (n->type == T_KEY && (n->key & pad_now)) {
				int dpad = n->key & 0xF0;
				if (dpad && nsfoc) continue;
				int null_only = n->action <= 0 || (sact[n->action] == 1 && sact[n->action + 1] == A_NULL);
				if (null_only) { scr_keys_block |= n->key; continue; }
				if (pressed(n->key)) { scr_run_actions(n->action); return 1; }
			}
			for (int k = 0; k < n->nkids && top < 64; k++) stack_[top++] = n->kid0 + k;
		}
	}
	if (scr_keys_block) { pad_now &= ~scr_keys_block; if (state != ST_SCREEN && !titled) return 0; }
	if (state != ST_SCREEN && !titled) return 0;
	if (pressed(PSP_CTRL_START) && !titled) { open_sys(); return 1; }
	if (s_foc_index() < 0 && nsfoc) scr_focus = sfoc[0].node;
	if (pressed(PSP_CTRL_UP)) s_move(0, -1);
	if (pressed(PSP_CTRL_DOWN)) s_move(0, 1);
	if (pressed(PSP_CTRL_LEFT)) s_move(-1, 0);
	if (pressed(PSP_CTRL_RIGHT)) s_move(1, 0);
	if (nsfoc && (pressed(PSP_CTRL_LTRIGGER) || pressed(PSP_CTRL_RTRIGGER))) {
		int i = s_foc_index(); i = (i + (pressed(PSP_CTRL_RTRIGGER) ? 1 : nsfoc - 1)) % nsfoc; scr_focus = sfoc[i].node;
	}
	unsigned el = now_ms() - state_since;
	int act = pressed(PSP_CTRL_CROSS);
	if (autoplay_ms && el >= (unsigned)(titled ? 1500 : autoplay_ms) && nsfoc) {   /* autoplay: cycle through the choices */
		if (titled) { begin_game(); return 1; }
		scr_focus = sfoc[scr_auto_n++ % nsfoc].node; act = 1;
	}
	if (act && s_foc_index() >= 0) {
		SNode *n = &snodes[scr_focus];
		lr_printf("screen", "activate node %d", scr_focus);
		state_since = now_ms();
		scr_run_actions(n->action);
	}
	return 1;
}
