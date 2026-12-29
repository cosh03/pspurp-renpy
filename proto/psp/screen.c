/* PSPURP Ren'Py player: screen-language subset (screens.bin from proto/screens.py). MIT.
 * #included by vn.c (shares its statics: eval, vars, str, files, textures, fonts, states).
 *
 * Gamepad model (as Ren'Py's): every button / imagebutton / textbutton / hotspot with an action is a focus rect.
 * D-pad moves to the nearest focusable in that direction (geometric), L / R step through all of them in reading
 * order, Cross activates, Circle runs the screen's cancel key (game_menu / K_ESCAPE) if it binds one, Start opens
 * the built-in menu. Focus is drawn as a white frame (plus the screen's own hover images / colours). */

enum { T_FIXED = 1, T_VBOX, T_HBOX, T_GRID, T_FRAME, T_TEXT, T_TEXTBUTTON, T_IMAGEBUTTON, T_BUTTON, T_IMAGE, T_NULL,
       T_IMAGEMAP, T_HOTSPOT, T_TIMER, T_KEY, T_BAR, T_FOR /* for x in list: kids per element (pyobj.c lists) */,
       T_INPUT /* text field: text = value expr (InputValue object), key = length, idle / hover = allow / exclude, repeat = default focus */,
       T_SET /* screen `$ name = expr`: cols = variable, text = expression; runs in document order before each layout */ };
enum { A_NULL, A_JUMP, A_JUMPX, A_CALL, A_RETURN, A_SETVAR, A_TOGGLE, A_SHOW, A_HIDE, A_TOGGLESCREEN, A_IF, A_PLAY,
       A_STOP, A_START, A_SHOWMENU, A_MAINMENU, A_QUIT, A_CODE /* game code: a native subroutine (pycompile.py) */,
       A_SHOWX, A_HIDEX /* a screen name computed at run time */, A_SCROLL /* viewport id expr, direction (+-1 vertical, +-2 horizontal), 1 = page */,
       A_NOTICE /* text expr: Notify(msg), OpenURL ("Link: <url>": the PSP opens no browser) */,
       A_CAPFOCUS, A_CLRFOCUS /* CaptureFocus / ClearFocus(name string id): the focused button's rect, for nearrect */,
       A_ACTV /* expr: an action list offset held in a variable (a screen parameter whose value is an action) */ };
#define SF_MODAL 1
#define SF_OK 2
#define SF_FOCUS 4
#define S_NONE (-0x7fffffff)
#define S_FRAC 0x10000000
#define S_DYN 0x30000000          /* + expression id: evaluated each layout (int = game px, float = fraction) */
/* field order = FIELDS in screens.py */
typedef struct {
	int type, cond, kid0, nkids, xpos, ypos, xanchor, yanchor, xoff, yoff, w, h, xmax, ymax, xmin, ymin, xfill, yfill,
	    spacing, cols, padx, pady, text, font, color, hcolor, scolor, icolor, idle, hover, sidle, shover, insens, bg, hbg,
	    action, sensitive, selected, hx, hy, hw, hh, timer, repeat, key, bval, brange, bdelay, bold, flags,
	    ext;          /* format 6: offset into sext[] ((key, value) pairs, key 0 ends), -1 none */
} SNode;
/* a node's extension words, parsed once (screens.py EXT_KEYS) */
enum { SX_BORD_L = 1, SX_BORD_T, SX_BORD_R, SX_BORD_B, SX_SBG, SX_SHBG, SX_IBG, SX_LEAD, SX_TXALIGN, SX_TYALIGN, SX_TALIGN, SX_ROT, SX_ALPHA, SX_ATL, SX_LSP, SX_FIT, SX_FG, SX_VP, SX_SFG, SX_DIMG, SX_DC, SX_DF, SX_BBASE, SX_BTHUMB, SX_BTHOFF, SX_BTHUMBH, SX_TXO, SX_TYO,
 SX_NAT, SX_BGW, SX_BGH, SX_BGX, SX_BGY, SX_VPID, SX_BVP, SX_BFLAGS, SX_BFG, SX_BAG, SX_BBB, SX_TBB, SX_TMIN, SX_BSTEP, SX_BVAR, SX_PDR, SX_PDB, SX_BGA, SX_FGW, SX_FGH, SX_FGX, SX_FGY, SX_FGA, SX_SAYW, SX_SCPS, SX_VADJ, SX_ONSHOW, SX_ONHIDE, SX_DCOL, SX_TRUNC, SX_GND, SX_DIMGH, SX_BFORE = 64, SX_BFOREH, SX_BAFT, SX_BAFTH, SX_FBB, SX_ABB, SX_OL, SX_OLC };
typedef struct { short bl, bt, br, bb; int sbg, shbg, ibg, lead, txa, tya, talign, rot, alpha, atl, lsp, fit, fg, vp, sfg, dimg, bbase, bthumb, bthoff, bthumbh, txo, tyo,
 	nat, bgw, bgh, bgx, bgy, vpid, bvp, bflags, bfg, bag, bbb, tbb, tmin, bstep, bvar, pdr, pdb, bga, fgw, fgh, fgx, fgy, fga, sayw, scps, vadj, onshow, onhide, dcol, trunc, gnd, dimgh, bfore, bforeh, baft, bafth, fbb, abb, ol, olc; } SExt;   /* pdr / pdb: right / bottom padding minus left / top (4-tuple padding) */
 /* ol / olc: the text's outline (px, -1 = none and no shadow, 0 = the player's own shadow rule) / its ABGR colour */
 /* nat: slots holding a plain image, drawn at its own size (NAT_*); bgw..bgy: a Frame() background's own size / offset;
  * vpid: viewport id (string); bvp: the viewport a bar shows (string); bflags 1 vertical 2 inverted; bfg / bag: gutters;
  * bbb / tbb: base / thumb Frame borders (packed bytes l t r b); tmin: thumb minimum; bstep / bvar: a movable bar */
 enum { NAT_BG = 1, NAT_HBG = 2, NAT_SBG = 4, NAT_SHBG = 8, NAT_IBG = 16, NAT_FG = 32, NAT_SFG = 64 };   /* fit: 1 xfit 2 yfit; fg: foreground file; vp: 1 viewport */
static const SExt sx_none = { 0, 0, 0, 0, -1, -1, -1, 0, -1, -1, -1, 0, 1000, -1, 0, 0, -1, 0, -1, -1, -1, -1, 0, -1, 0, 0,
 	0, 0, 0, 0, 0, -1, -1, 0, 0, 0, 0, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, 0, 0, -1, 0, -1, -1, -1, -1, -1, -1, 0, 0 };
static int nsext; static int *sext; static SExt *sxs; static int nsxs;
typedef struct { int name, root, flags, tag, ndef, *def; } SDef;

static int nscr, nsnode, nsact, scr_mm_var = -1, scr_ret_var = -1, scr_mm = -1;
static SDef *sdefs; static SNode *snodes; static int *sact;
static unsigned *s_timer_t0;     /* per node: when its timer (re)started */

#define MAXSS 8
typedef struct { int scr, call; unsigned t0; int layer, during, transient, serial; } SShown;   /* transient: ShowTransient (gone when the interaction ends) */   /* during: shown by an action while a screen was called */      /* layer: SS_SCREENS, or an image layer (`scene` there removes it) */
#define SS_SCREENS 0x7fffffff
static SShown sshown[MAXSS]; static int nsshown;
static int scr_resume_pc = -1, scr_focus = -1, scr_title_on, scr_auto_n;
static int s_prev_focus = -1, s_prev_key, s_prev_serial;     /* the focus before a called / modal screen was shown */
static int s_act_show;          /* a pressed button's actions are running: a screen they show is a popup that takes the focus */
static int s_foc_index(void);
/* focusables of the current layout pass */
#define MAXFOC 320
typedef struct { int node, imap, scr; float x, y, w, h; int key, nl, lv[2], lval[2], lf[2], vp, grp; float vy, vh; } SFoc;   /* grp: focus group (the outermost viewport, shared by copies; -1 none) */   /* vp: the viewport node it scrolls in (-1), vy / vh its visible band */    /* key, lv..: a `for` repetition */
static SFoc sfoc[MAXFOC]; static int nsfoc;
/* screen `for` loops: the repetition being laid out (focus key) and the loop variables' values (restored before a
 * button's actions run, as Ren'Py evaluates them at render time) */
static int s_key, s_key_next, s_nl, s_lv[2], s_lval[2], s_lf[2], scr_focus_key;
static int s_for_list[8], s_nfor;
static int scr_keys_block;
static int s_pass_scr = -1, s_cur_scr = -1;     /* the screen being laid out / whose button runs its actions (Hide()) */
static int s_in_open = -1, s_in_open_obj;          /* a screen input to give the keyboard (after the layout pass) */       /* buttons swallowed by `key ... action NullAction()` of shown screens */

static void open_slots(int saving, int back);
static void open_prefs(int back);
static void begin_game(void);
static void open_title(void);
static void open_sys(void);

static unsigned char *s_hasset;
static float *s_vscroll;          /* per viewport node: scrolled distance (screen px), 0 when its screen is shown */
/* per node: the viewport whose scroll it uses. The same `viewport` line reached through `use` from another screen
 * (the converter numbers viewport lines: EXT vp = 2 + line) shares one scroll: a called screen that `use`s the shown
 * one (chat_simulated_delay over chatroom) scrolls with it instead of showing a copy at another offset */
static int *s_vcanon;
#define SV(i) s_vscroll[s_vcanon ? s_vcanon[i] : (i)]
static int s_vp_top = -1;         /* the outermost viewport being laid out (focus group) */
static int s_stick_vp = -1;       /* the viewport (canon) the stick scrolled: the focus moves into its visible band */
static int s_pass_first;          /* first focus entry of the screen being laid out (copies of earlier ones replace them) */
static int s_hid_id = -1, s_hid_focus = -1, s_hid_key, s_hid_follow;      /* the last screen hidden and the focus then */
static int s_vp_cur = -1; static float s_vp_y, s_vp_h;      /* the viewport being laid out */
static float *s_vp_range, *s_vp_page; static unsigned *s_vp_seen, s_pass_no;
static void s_vp_adjust(int ni, int adj, float h, float mx);
static float s_adj_get(int adj, int *sid, const char *nm); static int s_sid_value, s_sid_range, s_sid_page;
static float *s_vp_lh, *s_vp_lr, *s_vp_box; static unsigned char *s_vp_drawn; static int *s_vp_ser, s_serial, s_cur_serial, s_follow;   /* adjustment viewports: last height / range, screen instance (show serial); s_follow: focus moved by the player   /* per viewport node: scrollable distance, visible height, layout pass it was last laid out in */
/* the viewport with that id (string) laid out most recently (Ren'Py: the current screen's widget of that id) */
static int s_vp_find(int sid, int isstr) {
	if (isstr != 1 || !sxs || !s_vp_seen) return -1;
	int best = -1;
	for (int i = 0; i < nsxs; i++) if (sxs[i].vpid >= 0 && (sxs[i].vpid == sid || !strcmp(str[sxs[i].vpid < nstr ? sxs[i].vpid : nstr], str[sid < nstr ? sid : nstr])) && s_vp_seen[i] && (best < 0 || s_vp_seen[i] > s_vp_seen[best])) best = i;
	return best;
}
static int s_mark_sets(int ni);
/* an image named at run time: the node's candidates (EXT dc / df pairs) by the string its expression gives */
static int s_imgx(int ni, int hov) {      /* hov: an imagebutton's hover picture (EXT dimgh) */
	SNode *n = &snodes[ni]; int d = !sxs ? -1 : hov ? sxs[ni].dimgh : sxs[ni].dimg, dflt = hov ? n->hover : n->idle;
	if (d < 0) return dflt;
	int f, v = eval_v(d, &f);
	if (f != 1) return dflt;
	const char *want = str[v >= 0 && v < nstr ? v : nstr];
	for (int o = n->ext; o >= 0 && o + 3 < nsext && sext[o]; o += 2)
		if (sext[o] == SX_DC && sext[o + 2] == SX_DF && sext[o + 1] < nstr && !strcmp(str[sext[o + 1]], want)) return sext[o + 3];
	for (int i = 0; i < ninl_img; i++)            /* not a candidate: an image name of the pak's {image=} table */
		if (!strcmp(inl_img[i].name, want)) { int ef = emoji_file(inl_img[i].cp); return ef >= 0 && ef < nfile ? ef : -1; }
	return -1;
}
static int s_img(int ni) { return s_imgx(ni, 0); }
static int *s_vc_first, *s_vc_scr, s_vc_n;
static void s_vcanon_walk(int ni, int scr, int depth) {
	if (ni < 0 || ni >= nsnode || depth > 80) return;
	int v = sxs[ni].vp - 2;
	if (v >= 0 && v < s_vc_n) {
		if (s_vc_first[v] < 0) { s_vc_first[v] = ni; s_vc_scr[v] = scr; }
		else if (s_vc_scr[v] != scr) s_vcanon[ni] = s_vc_first[v];
	}
	for (int k = 0; k < snodes[ni].nkids; k++) s_vcanon_walk(snodes[ni].kid0 + k, scr, depth + 1);
}
static void s_vcanon_build(void) {
	s_vcanon = malloc((nsnode + 1) * sizeof(int));
	if (!s_vcanon) return;
	for (int i = 0; i <= nsnode; i++) s_vcanon[i] = i;
	int mx = 0; for (int i = 0; i < nsnode; i++) if (sxs && sxs[i].vp - 2 >= mx) mx = sxs[i].vp - 1;
	if (!mx || !sxs) return;
	s_vc_n = mx; s_vc_first = malloc(mx * sizeof(int)); s_vc_scr = malloc(mx * sizeof(int));
	if (s_vc_first && s_vc_scr) { for (int i = 0; i < mx; i++) s_vc_first[i] = -1; for (int i = 0; i < nscr; i++) s_vcanon_walk(sdefs[i].root, i, 0); }
	free(s_vc_first); free(s_vc_scr); s_vc_first = s_vc_scr = NULL;
}
static void scr_load(void) {
	char path[320]; int len;
	data_path("screens.bin", path, sizeof path);
	unsigned char *b = slurp(path, &len);
	if (!b) return;
	int *w = (int *)(b + 4);
	int nf = w[3], nfo = (int)(sizeof(SNode) / 4);           /* fields per node: older paks have fewer (no ext) */
	if (memcmp(b, "RSC1", 4) || nf > nfo || nf < nfo - 1) { lr_printf("warn", "screens.bin: bad format"); free(b); return; }
	nscr = w[0]; nsnode = w[1]; nsact = w[2]; scr_mm_var = w[4]; scr_ret_var = w[5]; scr_mm = w[6];
	int *p = w + 7;
	sdefs = calloc(nscr + 1, sizeof(SDef));
	for (int i = 0; i < nscr; i++) {
		SDef *d = &sdefs[i]; d->name = *p++; d->root = *p++; d->flags = *p++; d->tag = *p++; d->ndef = *p++;
		d->def = malloc(d->ndef * 8 + 4); memcpy(d->def, p, d->ndef * 8); p += d->ndef * 2;
	}
	snodes = malloc(nsnode * sizeof(SNode) + 4);
	for (int i = 0; i < nsnode; i++) { int *d = (int *)&snodes[i]; memcpy(d, p, nf * 4); for (int k = nf; k < nfo; k++) d[k] = -1; p += nf; }
	sact = malloc(nsact * 4 + 4); memcpy(sact, p, nsact * 4); p += nsact;
	if ((unsigned char *)(p + 1) <= b + len && nf == nfo) {
		nsext = *p++; if ((unsigned char *)(p + nsext) > b + len) nsext = 0;
		sext = malloc(nsext * 4 + 4); memcpy(sext, p, nsext * 4);
	}
	nsxs = nsnode; sxs = malloc((nsnode + 1) * sizeof(SExt));
	for (int i = 0; i < nsnode; i++) {
		SExt *x = &sxs[i]; *x = sx_none;
		for (int o = snodes[i].ext; o >= 0 && o + 1 < nsext && sext[o]; o += 2) {
			int v = sext[o + 1];
			switch (sext[o]) {
			case SX_BORD_L: x->bl = v; break; case SX_BORD_T: x->bt = v; break; case SX_BORD_R: x->br = v; break; case SX_BORD_B: x->bb = v; break;
			case SX_SBG: x->sbg = v; break; case SX_SHBG: x->shbg = v; break; case SX_IBG: x->ibg = v; break; case SX_LEAD: x->lead = v; break;
			case SX_TXALIGN: x->txa = v; break; case SX_TYALIGN: x->tya = v; break; case SX_TALIGN: x->talign = v; break;
			case SX_ROT: x->rot = v; break; case SX_ALPHA: x->alpha = v; break; case SX_ATL: x->atl = v; break; case SX_LSP: x->lsp = v; break; case SX_FIT: x->fit = v; break; case SX_FG: x->fg = v; break; case SX_VP: x->vp = v; break; case SX_SFG: x->sfg = v; break; case SX_DIMG: x->dimg = v; break; case SX_BBASE: x->bbase = v; break; case SX_BTHUMB: x->bthumb = v; break; case SX_BTHOFF: x->bthoff = v; break; case SX_BTHUMBH: x->bthumbh = v; break; case SX_TXO: x->txo = v; break; case SX_TYO: x->tyo = v; break;
 case SX_NAT: x->nat = v; break; case SX_BGW: x->bgw = v; break; case SX_BGH: x->bgh = v; break; case SX_BGX: x->bgx = v; break; case SX_BGY: x->bgy = v; break;
 case SX_VPID: x->vpid = v; break; case SX_BVP: x->bvp = v; break; case SX_BFLAGS: x->bflags = v; break; case SX_BFG: x->bfg = v; break; case SX_BAG: x->bag = v; break;
 case SX_BBB: x->bbb = v; break; case SX_TBB: x->tbb = v; break; case SX_TMIN: x->tmin = v; break; case SX_BSTEP: x->bstep = v; break; case SX_BVAR: x->bvar = v; break; case SX_PDR: x->pdr = v; break; case SX_PDB: x->pdb = v; break;
 case SX_BGA: x->bga = v; break; case SX_FGW: x->fgw = v; break; case SX_FGH: x->fgh = v; break; case SX_FGX: x->fgx = v; break; case SX_FGY: x->fgy = v; break; case SX_FGA: x->fga = v; break; case SX_SAYW: x->sayw = v; break; case SX_SCPS: x->scps = v; break;
 case SX_VADJ: x->vadj = v; break; case SX_ONSHOW: x->onshow = v; break; case SX_ONHIDE: x->onhide = v; break; case SX_DCOL: x->dcol = v; break; case SX_TRUNC: x->trunc = v; break; case SX_GND: x->gnd = v; break; case SX_DIMGH: x->dimgh = v; break;
 case SX_BFORE: x->bfore = v; break; case SX_BFOREH: x->bforeh = v; break; case SX_BAFT: x->baft = v; break; case SX_BAFTH: x->bafth = v; break; case SX_FBB: x->fbb = v; break; case SX_ABB: x->abb = v; break;
 case SX_OL: x->ol = v; break; case SX_OLC: x->olc = v; break;
			}
		}
	}
	s_timer_t0 = calloc(nsnode + 1, 4);
	s_hasset = calloc(nsnode + 1, 1); s_vscroll = calloc(nsnode + 1, sizeof(float));
	s_vcanon_build();
	s_vp_range = calloc(nsnode + 1, sizeof(float)); s_vp_page = calloc(nsnode + 1, sizeof(float)); s_vp_seen = calloc(nsnode + 1, sizeof(unsigned));
	s_vp_lh = calloc(nsnode + 1, sizeof(float)); s_vp_lr = calloc(nsnode + 1, sizeof(float)); s_vp_ser = calloc(nsnode + 1, sizeof(int)); s_vp_drawn = calloc(nsnode + 1, 1); s_vp_box = calloc(nsnode * 4 + 4, sizeof(float));
	for (int i = 0; i < nscr; i++) if (sdefs[i].root >= 0 && sdefs[i].root < nsnode) s_mark_sets(sdefs[i].root);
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
static int s_onshow_q[8], s_nonshow, s_fire_ms, s_fire_node, s_fire_rep, s_fire_scr = -1, s_hide_quiet;          /* `on "show"` action lists waiting for the next screen update */
static void scr_run_actions_from_code(int off);
static void scr_hide(int id) {
	int i = scr_find(id);
	if (i < 0) return;
	memmove(&sshown[i], &sshown[i + 1], (nsshown - i - 1) * sizeof(SShown)); nsshown--;
	s_hid_id = id; s_hid_focus = scr_focus; s_hid_key = scr_focus_key; s_hid_follow = s_follow;
	{ int fi = s_foc_index(); if (fi < 0 || sfoc[fi].scr == id) scr_focus = -1; }    /* (focus elsewhere stays: a hint panel going away) */
	int r = id >= 0 && id < nscr ? sdefs[id].root : -1;
	if (r >= 0 && sxs && sxs[r].onhide > 0 && !s_hide_quiet) scr_run_actions_from_code(sxs[r].onhide);     /* on "hide" */
}
static void reset_timers(int n) {
	if (n < 0 || n >= nsnode) return;
	s_timer_t0[n] = now_ms();
	for (int k = 0; k < snodes[n].nkids; k++) reset_timers(snodes[n].kid0 + k);
}
/* pairs: (var, value, is_str) already evaluated */
static int scr_show_layer = SS_SCREENS;      /* the layer the next scr_show puts its screen on */
/* `scene` on an image layer: screens shown on that layer (renpy.show_screen(_layer=...), show screen ... onlayer) go */
static void scr_scene(int layer) { for (int i = nsshown - 1; i >= 0; i--) if (sshown[i].layer == layer) scr_hide(sshown[i].scr); }
/* Ren'Py's `call screen` shows the screen transient under its TAG (the screen's name when it has none): when the
 * interaction ends, whatever screen holds that tag goes, also one that replaced it during the call
 * (customization tabs: [Hide(), Show("customization_" + page)] with `tag menu`, then Return() from the new one). */
static int s_call_tag[8], s_ncall_tag;
static int scr_tag_key(int id) { return sdefs[id].tag >= 0 ? sdefs[id].tag : sdefs[id].name; }
static int scr_tag_eq(int a, int b) { return a == b || !strcmp(str[a], str[b]); }
static void s_vscroll_clear(int ni, int depth) {     /* a newly shown screen's own viewports start at the top */
	if (ni < 0 || ni >= nsnode || depth > 80) return;
	if (sxs && sxs[ni].vp && (!s_vcanon || s_vcanon[ni] == ni)) s_vscroll[ni] = 0;
	for (int k = 0; k < snodes[ni].nkids; k++) s_vscroll_clear(snodes[ni].kid0 + k, depth + 1);
}
static int s_restoring;          /* a save's shown screens come back: parameters are the saved variables, no `on "show"` */
static void scr_show(int id, int call, const int *pv, int np);
static int scr_saved_list(const char **names, int *layers, int max) {
	int n = 0;
	for (int i = 0; i < nsshown && n < max; i++) if (!sshown[i].call && !sshown[i].transient && !sshown[i].during) { names[n] = str[sdefs[sshown[i].scr].name]; layers[n++] = sshown[i].layer; }
	return n;
}
static void scr_restore(const char *name, int layer) {
	for (int id = 0; id < nscr; id++) if (sdefs[id].root >= 0 && !strcmp(str[sdefs[id].name], name)) {
		s_restoring = 1; scr_show_layer = layer; scr_show(id, 0, NULL, 0); s_restoring = 0; return;
	}
}
static void scr_show(int id, int call, const int *pv, int np) {
	if (id < 0 || id >= nscr || sdefs[id].root < 0) return;
	SDef *d = &sdefs[id];
	if (call && s_ncall_tag < 8) s_call_tag[s_ncall_tag++] = scr_tag_key(id);
	if (d->tag >= 0) for (int i = nsshown - 1; i >= 0; i--) if (sshown[i].scr != id && sdefs[sshown[i].scr].tag == d->tag) scr_hide(sshown[i].scr);
	s_hide_quiet = 1; scr_hide(id); s_hide_quiet = 0;          /* (replaced: no `on "hide"`) */
	if (nsshown >= MAXSS) scr_hide(sshown[0].scr);
	/* Ren'Py binds the arguments first, then runs the defaults (a `default x = f(param)` sees the passed value);
	   a default whose variable was passed keeps the passed value */
	for (int i = 0; i < np; i++) { int v = pv[i * 3]; if (v < nvar) { vars[v] = pv[i * 3 + 1]; var_str[v] = pv[i * 3 + 2]; } }
	if (!s_restoring) for (int i = 0; i < d->ndef; i++) {
		int v = d->def[i * 2], passed = 0;
		for (int j = 0; j < np; j++) if (pv[j * 3] == v) { passed = 1; break; }
		if (!passed && v < nvar) { int f; vars[v] = eval_v(d->def[i * 2 + 1], &f); var_str[v] = (unsigned char)f; }
	}
	int at = nsshown;          /* screens on an image layer (master) stay below the screens layer, whatever the show order */
	while (at > 0 && sshown[at - 1].layer > scr_show_layer) at--;
	memmove(&sshown[at + 1], &sshown[at], (nsshown - at) * sizeof(SShown));
	sshown[at].scr = id; sshown[at].call = call; sshown[at].t0 = now_ms(); sshown[at].layer = scr_show_layer;
	sshown[at].during = !call && (state == ST_SCREEN || (act_mode && act_state == ST_SCREEN));
	sshown[at].transient = scr_show_transient; scr_show_transient = 0; sshown[at].serial = ++s_serial; nsshown++;
	scr_show_layer = SS_SCREENS;
	reset_timers(d->root);
	/* the same screen again (called again after its interaction ended, or re-shown): Ren'Py's replacement keeps the
	 * viewports' state; here also the focus (a chat that calls its delay screen every message kept losing both) */
	if (s_hid_id == id && s_hid_focus >= 0) { scr_focus = s_hid_focus; scr_focus_key = s_hid_key; s_follow = s_hid_follow; }
	else {
		if (s_vscroll) s_vscroll_clear(d->root, 0);
		s_follow = 0;
		/* Ren'Py moves no focus when a screen is shown; a called / modal one gets the first focus here unless it has
		 * no buttons (block_progression over a chat: the focus went back to the start every hint) */
		/* also a screen a pressed button shows (Confirm's non-modal confirm screen over a called screen: Cross pressed
		 * the button under it again); the old focus comes back when it has no buttons */
		if (call || (d->flags & SF_MODAL) || s_act_show) { if (scr_focus >= 0) { s_prev_focus = scr_focus; s_prev_key = scr_focus_key; s_prev_serial = s_serial; } scr_focus = -1; }
	}
	s_hid_id = -1;
	if (d->root >= 0 && sxs && sxs[d->root].onshow > 0 && s_nonshow < 8 && !s_restoring) s_onshow_q[s_nonshow++] = sxs[d->root].onshow;
	if (lq_ok(&lq_show, id * 2 + call)) lr_printf("screen", "show %s%s", str[d->name], call ? " (call)" : "");
}
static void scr_reset(void) {
	s_ncall_tag = 0; nsshown = 0; scr_focus = -1; scr_title_on = 0; scr_resume_pc = -1;
	if (scr_mm_var >= 0 && scr_mm_var < nvar) vars[scr_mm_var] = 0;
}
static void scr_eval_pairs(const int *c, int n, int *pv) {
	gc_lock++;           /* the values wait in a C array until the screen is shown */
	for (int i = 0; i < n; i++) { pv[i * 3] = c[i * 2]; pv[i * 3 + 1] = eval_v(c[i * 2 + 1], &pv[i * 3 + 2]); }
	gc_lock--;
}
/* OP_SCREEN mode id n (var expr)*n; returns 1 when the interpreter must wait (call screen) */
static int scr_op(const int *c) {
	int mode = c[1], id = c[2], n = c[3], pv[3 * 32];
	int lay = mode >> 8; mode &= 0xff; if (mode > 3) mode = 3;     /* kind in the low byte (0 show, 1 call, 2 hide, 3 show on a layer), layer + 128 above */
	if (n > 32) n = 32;
	if (id <= -2) {       /* the name is an expression (renpy.show_screen(var)): the screen of that name, if any */
		int r = eval(-id - 2); const char *nm = expr_str == 1 ? str[r >= 0 && r < nstr ? r : nstr] : NULL; id = -1;
		for (int i = 0; nm && i < nscr; i++) if (!strcmp(str[sdefs[i].name], nm)) { id = i; break; }
		if (id < 0) { if (mode != 2) lr_printf("warn", "screen %s: not available, skipped", nm ? nm : "?"); return 0; }
	}
	if (mode == 2) { scr_hide(id); return 0; }
	if (id < 0 || id >= nscr || sdefs[id].root < 0) { if (mode == 1) lr_printf("warn", "call screen %d: not available, skipped", id); return 0; }
	scr_eval_pairs(&c[4], n, pv);
	if (lay) scr_show_layer = lay - 128;     /* shown / called on an image layer (a called `layer "master"` screen stays below the popups shown there later) */
	scr_show(id, mode == 1, pv, n); scr_show_layer = SS_SCREENS;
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
	if (v >= S_DYN) { int r = eval(v - S_DYN); return expr_str == 4 ? vf(r, 4) * full : r * atl_sc; }   /* expression (pycompile) */
	if (v > S_FRAC / 2) return (v - S_FRAC) / 10000.f * full;
	return (float)v;
}
/* per screen pass memo of node conditions and `for` lists (kind 1 / 2) by node and loop repetition: a pass asked
 * the same `if` of a node many times (every measure of every ancestor), a third of a chat frame. Values only change
 * between passes (screen python runs at the start of one). The memo is on while scr_pass runs (s_mc_on). */
static unsigned s_mc_gen = 1; static int s_mc_on, s_mc_off;
#define S_VM_N 4096
typedef struct { unsigned gen; int ni, key, kind, v, f; } SVMemo;
static SVMemo *s_vm;
static SVMemo *s_vm_get(int kind, int ni, int *hit) {
	*hit = 0;
	if (!s_mc_on || s_mc_off || (debug_flags & 0x10000)) return NULL;
	if (!s_vm) { s_vm = calloc(S_VM_N, sizeof *s_vm); if (!s_vm) return NULL; }
	unsigned h = (((unsigned)ni * 0x9E3779B1u ^ (unsigned)s_key * 0x85EBCA77u ^ (unsigned)kind) * 0x165667B1u) >> 20;
	for (int p = 0; p < 16; p++) {
		SVMemo *m = &s_vm[(h + p) & (S_VM_N - 1)];
		if (m->gen != s_mc_gen) { m->gen = s_mc_gen; m->ni = ni; m->key = s_key; m->kind = kind; return m; }   /* caller fills v / f */
		if (m->ni == ni && m->key == s_key && m->kind == kind) { *hit = 1; return m; }
	}
	return NULL;
}
static int s_cond(const SNode *n) {
	if (n->type == T_SET) return 0;
	if (n->cond < 0) return 1;
	int hit; SVMemo *m = s_vm_get(1, (int)(n - snodes), &hit);
	if (hit) return m->v;
	int r = eval_cond(n->cond) != 0;
	if (m) { m->v = r; m->f = 0; }
	return r;
}
/* screen python (`$ x = ...`, T_SET): Ren'Py runs it while it evaluates the screen, before layout, in document
 * order; a set inside a hidden container (its condition false) doesn't run. s_hasset: the subtree holds a T_SET */
static int s_mark_sets(int ni) {
	SNode *n = &snodes[ni]; int r = n->type == T_SET;
	for (int k = 0; k < n->nkids; k++) r |= s_mark_sets(n->kid0 + k);
	s_hasset[ni] = (unsigned char)r; return r;
}
static void s_run_sets_kids(const SNode *n) {
	for (int k = 0; k < n->nkids; k++) {
		int ci = n->kid0 + k; SNode *c = &snodes[ci];
		if (!s_hasset[ci]) continue;
		if (c->type == T_SET) {
			if ((c->cond < 0 || eval(c->cond)) && c->cols >= 0 && c->cols < nvar) { int f, v = eval_v(c->text, &f); vars[c->cols] = v; var_str[c->cols] = (unsigned char)f; }
		} else if (c->type != T_FOR && s_cond(c)) s_run_sets_kids(c);    /* a for body runs its sets per repetition */
	}
}
static void s_run_sets(int root) { if (s_hasset && root >= 0 && s_hasset[root]) { if (snodes[root].type == T_SET) return; s_run_sets_kids(&snodes[root]); } }
static int s_focusable(const SNode *n) {
	if (n->type == T_INPUT) return n->text >= 0;
	if (n->type == T_BAR) { int i = (int)(n - snodes); return n->action > 0 && sxs && i >= 0 && i < nsxs && !(sxs[i].bflags & 1) && sxs[i].bvar >= 0; }   /* a movable horizontal bar (Left / Right) */
	return (n->type == T_TEXTBUTTON || n->type == T_IMAGEBUTTON || n->type == T_BUTTON || n->type == T_HOTSPOT) && n->action > 0;
}
static int s_sensitive(const SNode *n) { return n->sensitive < 0 || eval(n->sensitive); }
static int s_selected(const SNode *n) {
	if (n->selected >= 0) return eval(n->selected) != 0;
	if (n->action <= 0 || sact[n->action] < 1) return 0;
	const int *a = &sact[n->action + 1];
	if (a[0] == A_SETVAR && a[1] < nvar) { int v = eval(a[2]), s = expr_str; return s == 1 && var_str[a[1]] == 1 ? !strcmp(str[v < nstr ? v : nstr], str[vars[a[1]] < nstr ? vars[a[1]] : nstr]) : vars[a[1]] == v && var_str[a[1]] == s; }
	if (a[0] == A_TOGGLE && a[1] < nvar && a[2] > 0) { int f, v = eval_v(a[2] - 1, &f); return v_eq(vars[a[1]], var_str[a[1]], v, f, 0); }
	if (a[0] == A_TOGGLE && a[1] < nvar) return vars[a[1]] != 0;
	return 0;
}
static int s_file_ok(int f) { return f >= 0 && f < nfile; }
static float s_pos_req[4] = { NAN, NAN, NAN, NAN }; static unsigned char s_pos_rel[4];   /* a transform's xpos ypos xanchor yanchor (NAN: not set) for the next s_lay_node */
static int s_crop_node = -1; static float s_crop_f[4];   /* crop of node s_crop_node: fractions of its own size */
/* ATL crop (x, y, w, h) of a w x h child, kept inside it -> cr (pixels); 0 = no crop */
static int s_crop_rect(const AtlState *a, float w, float h, float *cr) {
	if (!(a->v[AP_CROPW] > 0) || !(a->v[AP_CROPH] > 0) || w <= 0 || h <= 0) return 0;
	float x = a->rel[AP_CROPX] ? a->v[AP_CROPX] * w : a->v[AP_CROPX], y = a->rel[AP_CROPY] ? a->v[AP_CROPY] * h : a->v[AP_CROPY];
	float cw = a->rel[AP_CROPW] ? a->v[AP_CROPW] * w : a->v[AP_CROPW], ch = a->rel[AP_CROPH] ? a->v[AP_CROPH] * h : a->v[AP_CROPH];
	if (x < 0) x = 0; if (y < 0) y = 0; if (x + cw > w) cw = w - x; if (y + ch > h) ch = h - y;
	if (cw <= 0 || ch <= 0) return 0;
	cr[0] = x; cr[1] = y; cr[2] = cw; cr[3] = ch; return 1;
}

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
	if (fr->kind == 8) {                 /* dynamic text: drawn into its measured box (top-left) */
		float tw, th; char tb[160]; dyn_text(fr, tb, sizeof tb, &tw, &th);
		FileRec r = *fr; r.ox = 500; r.oy = 1000; draw_dyn_text(&r, x, y, tw > 0 ? w / tw : 1, color >> 24); return;
	}
	if (fr->kind == 10) {                /* one picture per element of a list variable (each in the same box) */
		int k = each_of(f); if (k < 0 || !fr->ow || !fr->oh) return;
		int v = each_var[k]; if (v < 0 || v >= nvar || var_str[v] != VT_LIST) return;
		HObj *l = H(vars[v]); float sx = w / fr->ow, sy = h / fr->oh;
		for (int i = 0; i < l->cnt; i++) {
			if (l->f[i] != VT_STR) continue;
			const char *el = S_(l->v[i]);
			for (int j = 0; j < each_n[k]; j++) if (!strcmp(S_(each_rows[k][2 * j]), el)) {
				int cf = ent_file(each_rows[k][2 * j + 1]); if (cf < 0 || cf == f) break;
				s_draw_file(cf, x, y, files[cf].ow * sx, files[cf].oh * sy, color); break;
			}
		}
		return;
	}
	if (fr->kind == 11) { draw_parts(f, x, y, w, h, color); return; }
	if (fr->kind == 9) {                 /* group: children at their offsets, scaled with the box */
		int g = grp_of(f); if (g < 0 || !fr->ow || !fr->oh) return;
		float sx = w / fr->ow, sy = h / fr->oh;
		for (int k = 0; k < grp_n[g]; k++) {
			int cf = ent_file(grp_kids[g][k].f); if (cf < 0 || cf >= nfile || cf == f) continue;
			FileRec *c = &files[cf];
			if (c->kind == 1 && !(c->color >> 24)) continue;
			if (c->kind == 1) continue;           /* (a solid fills the box: not meant inside a group) */
			s_draw_file(cf, x + grp_kids[g][k].x * sx, y + grp_kids[g][k].y * sy, c->ow * sx, c->oh * sy, color);
		}
		return;
	}
	if (fr->kind != 0) return;
	Tex *tx = get_tex(f);
	if (!tx || !fr->ow || !fr->oh) return;
	float sx = w / fr->ow, sy = h / fr->oh, ex = tx->extra / 1000.f;
	int fmt = tex_psm(tx);
	for (int i = 0; i < tx->ntiles; i++) {
		Tile *t = &tx->tl[i];
		blit(t->px, fmt, t->w, t->h, t->stride, x + (fr->ox + t->x * ex) * sx, y + (fr->oy + t->y * ex) * sy, t->w * ex * sx, t->h * ex * sy, color, 1);
	}
}
/* the part (sx, sy, sw, sh) of an image file (logical pixels) drawn into (dx, dy, dw, dh) */
static void s_draw_part(int f, float sx, float sy, float sw, float sh, float dx, float dy, float dw, float dh, unsigned color) {
	if (!s_file_ok(f) || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return;
	FileRec *fr = &files[f];
	if (fr->kind == 1) { fill_rect(dx, dy, dw, dh, (fr->color & 0xFFFFFF) | ((((fr->color >> 24) * (color >> 24)) / 255) << 24)); return; }
	if (fr->kind != 0) return;
	Tex *tx = get_tex(f);
	if (!tx) return;
	float kx = dw / sw, ky = dh / sh, ex = tx->extra / 1000.f;
	int fmt = tex_psm(tx), bpp = fmt == GU_PSM_T8 ? 1 : 2;
	for (int i = 0; i < tx->ntiles; i++) {
		Tile *t = &tx->tl[i];
		float lx = fr->ox + t->x * ex, ly = fr->oy + t->y * ex, lw = t->w * ex, lh = t->h * ex;    /* the tile, logical */
		float x0 = lx > sx ? lx : sx, y0 = ly > sy ? ly : sy, x1 = lx + lw < sx + sw ? lx + lw : sx + sw, y1 = ly + lh < sy + sh ? ly + lh : sy + sh;
		if (x1 <= x0 || y1 <= y0) continue;
		int u0 = (int)((x0 - lx) / ex), v0 = (int)((y0 - ly) / ex), u1 = (int)((x1 - lx) / ex + 0.999f), v1 = (int)((y1 - ly) / ex + 0.999f);
		if (u1 > t->w) u1 = t->w; if (v1 > t->h) v1 = t->h;
		if (u1 <= u0 || v1 <= v0) continue;
		int ua = u0 & (bpp == 1 ? ~15 : ~7);   /* the GE wants a 16-byte aligned texture address: start the row at ua, skip to u0 */
		blit_uoff = u0 - ua;
		blit((char *)t->px + (v0 * t->stride + ua) * bpp, fmt, u1 - u0, v1 - v0, t->stride,
		     dx + (lx + u0 * ex - sx) * kx, dy + (ly + v0 * ex - sy) * ky, (u1 - u0) * ex * kx, (v1 - v0) * ex * ky, color, 1);
		blit_uoff = 0;
	}
}
/* a background: Frame(image, borders) drawn as 9 parts (corners kept, edges and middle stretched), else whole */
/* an expression as a number (ints and VT_FLT floats: 42.0 / range=100.0 bar values) */
static float s_evf(int e) { int f, v = eval_v(e, &f); return vf(v, f); }
static void s_draw_bg(int f, float x, float y, float w, float h, unsigned color, const SExt *e) {
	f = ent_file(f);
	if (!s_file_ok(f)) return;
	FileRec *fr = &files[f];
	if (!e || fr->kind != 0 || !(e->bl || e->bt || e->br || e->bb) || !fr->ow || !fr->oh) { s_draw_file(f, x, y, w, h, color); return; }
	float W = fr->ow, H = fr->oh, l = e->bl, t = e->bt, r = e->br, b = e->bb;
	if (l + r > w) { float k = w / (l + r); l *= k; r *= k; }
	if (t + b > h) { float k = h / (t + b); t *= k; b *= k; }
	float sxs_[3] = { 0, e->bl, W - e->br }, sws[3] = { e->bl, W - e->bl - e->br, e->br };
	float sys_[3] = { 0, e->bt, H - e->bb }, shs[3] = { e->bt, H - e->bt - e->bb, e->bb };
	float dxs[3] = { x, x + l, x + w - r }, dws[3] = { l, w - l - r, r }, dys[3] = { y, y + t, y + h - b }, dhs[3] = { t, h - t - b, b };
	for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) s_draw_part(f, sxs_[i], sys_[j], sws[i], shs[j], dxs[i], dys[j], dws[i], dhs[j], color);
}
/* a background / foreground slot: a plain image at its own size (Ren'Py), a Frame() at its own xysize / offset */
static void s_draw_slot(int f, float x, float y, float w, float h, const SExt *e, int natbit) {
	int ef = ent_file(f);
	if (!s_file_ok(ef)) return;
	if (e && (e->nat & natbit) && (files[ef].kind == 0 || files[ef].kind == 9 || files[ef].kind == 10 || files[ef].kind == 11) && files[ef].ow && files[ef].oh) {
		s_draw_file(f, x, y, files[ef].ow, files[ef].oh, 0xFFFFFFFF); return;
	}
	if (e) {      /* the slot's own size / alignment / offset inside the window (bg: bgw.., fg: fgw..) */
		int fg = natbit >= NAT_FG, gw = fg ? e->fgw : e->bgw, gh = fg ? e->fgh : e->bgh, gx = fg ? e->fgx : e->bgx, gy = fg ? e->fgy : e->bgy, ga = fg ? e->fga : e->bga;
		float nw = gw > 0 ? gw : w, nh = gh > 0 ? gh : h;
		if (ga & 0xffff) x += (w - nw) * ((ga & 0xffff) - 1) / 1000.0f;
		if (ga >> 16) y += (h - nh) * ((ga >> 16) - 1) / 1000.0f;
		x += gx; y += gy; w = nw; h = nh;
	}
	s_draw_bg(f, x, y, w, h, 0xFFFFFFFF, e);
}
static const SExt *s_x(const SNode *n) { int i = (int)(n - snodes); return sxs && i >= 0 && i < nsxs ? &sxs[i] : &sx_none; }
static void s_frame(float x, float y, float w, float h, unsigned c, int t) {
	fill_rect(x - t, y - t, w + 2 * t, t, c); fill_rect(x - t, y + h, w + 2 * t, t, c);
	fill_rect(x - t, y, t, h, c); fill_rect(x + w, y, t, h, c);
}
/* a screen input's shown text: value.get_text() (+ a caret while it has the keyboard) */
static const char *s_input_text(const SNode *n, int *objp) {
	static char b[2][320]; static int k, c_get = -2; k ^= 1; b[k][0] = 0;
	int f, obj = eval_v(n->text, &f); if (objp) *objp = f == VT_OBJ ? obj : 0;
	if (f != VT_OBJ) return b[k];
	int rf, r = py_mcall(obj, f, "get_text", &c_get, NULL, NULL, 0, &rf);
	v_str(r, rf, b[k], sizeof b[k]);
	if (rf == 0 && r == 0) b[k][0] = 0;
	if (state == ST_INPUT && in_scr && obj == in_obj) {        /* the field being typed in: a blinking caret (Ren'Py draws one) */
		size_t l = strlen(b[k]); if (l + 2 < sizeof b[k]) { b[k][l] = (now_ms() / 400) & 1 ? '_' : ' '; b[k][l + 1] = 0; }
	}
	return b[k];
}
static const SExt *s_x(const SNode *n);
static int s_say_node(const SNode *n) {     /* a `what` text of the say / nvl screen showing the current line */
	return s_x(n)->sayw && (state == ST_SAY || back_state == ST_SAY) && say_text >= 0 && (say_scr(say_char) >= 0 ||
	       (say_char >= 0 && say_char < nchar && chars[say_char].nvl && nvl_scr >= 0));
}
/* a pass asks a text node's (interpolated) text at every measure and draw: memoized per pass (kind 3), the strings
 * kept in an arena that is reused by the next pass */
#define S_TA_SIZE 32768
static char *s_tarena; static int s_tused; static unsigned s_tgen;
static const char *s_text(const SNode *n) {
	if (n->type == T_INPUT) return s_input_text(n, NULL);
	int hit = 0; SVMemo *m = n->text >= 0 ? s_vm_get(3, (int)(n - snodes), &hit) : NULL;
	if (m && hit) return m->f ? say_buf : s_tarena + m->v;
	const char *t = n->text >= 0 ? xs(n->text) : "";
	if (s_say_node(n) && !strcmp(t, say_buf)) t = say_buf;       /* the line being said: it types out */
	if (m) {
		if (s_tgen != s_mc_gen) { s_tgen = s_mc_gen; s_tused = 0; }
		if (!s_tarena) s_tarena = malloc(S_TA_SIZE);
		int l = (int)strlen(t) + 1;
		if (t == say_buf) { m->v = 0; m->f = 1; }
		else if (s_tarena && s_tused + l <= S_TA_SIZE) { memcpy(s_tarena + s_tused, t, l); m->v = s_tused; m->f = 0; s_tused += l; }
		else m->gen = 0;
	}
	return t;
}
/* a text that must stay on one line in its width (a game's truncating text displayable): cut, "..." added */
static const char *s_trunc(const char *t, int fi, float maxw) {
	static char b[2][256]; static int k;
	if (text_w(&fonts[fi], t, t + strlen(t)) <= maxw) return t;
	k ^= 1; int l = (int)strlen(t); if (l > 250) l = 250;
	float ew = text_w(&fonts[fi], "...", NULL);
	if (!strchr(t, MK)) {        /* plain text: one walk, the longest prefix (whole characters) that fits with the "..." */
		const char *q = t; float w = 0; int best = 0;
		while (q < t + l) {
			const char *c0 = q; float ga = glyph_adv(&fonts[fi], glyph(&fonts[fi], utf8(&q)), NULL);
			if (q > t + l) break;                                     /* (a character cut by the 250 byte limit) */
			w += ga; if (w + ew > maxw) { (void)c0; break; }
			best = (int)(q - t);
		}
		l = best;
	} else
	while (l > 0 && text_w(&fonts[fi], t, t + l) + ew > maxw) { l--; while (l > 0 && (t[l] & 0xC0) == 0x80) l--; }
	memcpy(b[k], t, l); strcpy(b[k] + l, "..."); return b[k];
}
static float s_pad(int v, float d) { return v == S_NONE ? d : sv(v, 0, d); }

static void s_measure(int ni, float aw, float ah, float *ow, float *oh);
static void s_lay(int ni, float ax, float ay, float aw, float ah);
static int s_raw;               /* s_measure without the node's own transform */
static unsigned s_t0;           /* show time of the screen being laid out (its transforms run from it) */
/* T_FOR: text = list expression, cols = loop variable, idle = 1 vbox / 2 hbox / 0 fixed (the parent's layout).
 * lay = 0: size only (*ow, *oh); 1: lay the repetitions out at (x, y) */
/* a box_wrap hbox: its children (and the repetitions of `for` loops in it) flow in rows across the offered width */
typedef struct { int on, n; float wx, wy, wrow, w, aw, sp, x0, y0; } SFlow;
static SFlow s_flow;
static void s_flow_item(int ki, int lay, float cw, float ch) {
	if (s_flow.n && s_flow.wx + s_flow.sp + cw > s_flow.aw) { s_flow.wy += s_flow.wrow + s_flow.sp; s_flow.wx = 0; s_flow.wrow = 0; }
	else if (s_flow.n) s_flow.wx += s_flow.sp;
	if (lay && ki >= 0) s_lay(ki, s_flow.x0 + s_flow.wx, s_flow.y0 + s_flow.wy, cw, ch);
	s_flow.wx += cw; if (ch > s_flow.wrow) s_flow.wrow = ch; if (s_flow.wx > s_flow.w) s_flow.w = s_flow.wx; s_flow.n++;
}
static int s_wraps(const SNode *n) {
	if (n->type != T_HBOX) return 0;
	for (int k = 0; k < n->nkids; k++) if (snodes[n->kid0 + k].type == T_FOR && snodes[n->kid0 + k].idle == 3) return 1;
	return 0;
}
static void s_measure(int ni, float aw, float ah, float *ow, float *oh);
static void s_for(int ni, int lay, float x, float y, float aw, float ah, float *ow, float *oh);
/* the wrapping hbox ni: size (lay 0) or lay out at (x, y) in the offered width aw */
static void s_wrap_box(int ni, int lay, float x, float y, float aw, float ah, float *ow, float *oh) {
	SNode *n = &snodes[ni]; float sp = n->spacing == S_NONE ? 0 : sv(n->spacing, 0, 0);
	SFlow saved = s_flow;
	memset(&s_flow, 0, sizeof s_flow); s_flow.on = 1; s_flow.aw = aw; s_flow.sp = sp; s_flow.x0 = x; s_flow.y0 = y;
	for (int k = 0; k < n->nkids; k++) {
		SNode *c = &snodes[n->kid0 + k]; if (!s_cond(c)) continue;
		if (c->type == T_FOR && c->idle == 3) { float a, b; s_for(n->kid0 + k, lay, x, y, aw, ah, &a, &b); continue; }
		if (c->type == T_TIMER || c->type == T_KEY) { if (lay) s_lay(n->kid0 + k, x, y, aw, ah); continue; }
		float cw, ch; s_measure(n->kid0 + k, aw, ah, &cw, &ch); s_flow_item(n->kid0 + k, lay, cw, ch);
	}
	if (ow) { *ow = s_flow.w; *oh = s_flow.wy + s_flow.wrow; }
	s_flow = saved;
}
static void s_for(int ni, int lay, float x, float y, float aw, float ah, float *ow, float *oh) {
	SNode *n = &snodes[ni]; float w = 0, h = 0, sp = n->spacing == S_NONE ? 0 : sv(n->spacing, 0, 0);
	int lf, lst, var = n->cols;
	{ int hit; SVMemo *m = s_vm_get(2, ni, &hit); if (hit) { lst = m->v; lf = m->f; } else { lst = eval_v(n->text, &lf); if (m) { m->v = lst; m->f = lf; } } }
	if (lf != 2 || var < 0 || var >= nvar || s_nfor >= 8) { if (ow) { *ow = 0; *oh = 0; } return; }
	s_for_list[s_nfor++] = lst;
	int ov = vars[var], of = var_str[var], okey = s_key, onl = s_nl;
	float wx = 0, wy = 0, wrow = 0;
	for (int i = 0; i < H(lst)->cnt && i < 64; i++) {
		vars[var] = H(lst)->v[i]; var_str[var] = H(lst)->f[i];
		s_key = (int)(((unsigned)okey * 0x9E3779B1u + (unsigned)ni * 0x85EBCA77u + (unsigned)i * 0xC2B2AE3Du) | 1u);   /* the repetition's identity: its loop path (stable across passes, whatever was measured) */
		if (onl < 2) { s_lv[onl] = var; s_lval[onl] = vars[var]; s_lf[onl] = var_str[var]; }
		s_nl = onl + 1;
		if (s_hasset[ni]) s_run_sets_kids(n);
		float cw, ch, iw = 0, ih = 0; int first = 1;
		if (i && n->idle == 1) h += sp;
		if (i && n->idle == 2) w += sp;
		if (n->idle == 3 && s_flow.on) {         /* in a wrapping hbox: each repetition is one item of its flow */
			float rw = 0, rh = 0;
			for (int k = 0; k < n->nkids; k++) if (s_cond(&snodes[n->kid0 + k])) { float a2, b2; s_measure(n->kid0 + k, aw, ah, &a2, &b2); rw += a2; if (b2 > rh) rh = b2; }
			int nk = 0; for (int k = 0; k < n->nkids; k++) if (s_cond(&snodes[n->kid0 + k])) nk++;
			if (nk == 1) { for (int k = 0; k < n->nkids; k++) if (s_cond(&snodes[n->kid0 + k])) s_flow_item(n->kid0 + k, lay, rw, rh); }
			else {                     /* several children per repetition: placed side by side in one item */
				s_flow_item(-1, 0, rw, rh);
				float ix = s_flow.x0 + s_flow.wx - rw, iy = s_flow.y0 + s_flow.wy;
				for (int k = 0; k < n->nkids && lay; k++) { SNode *kn = &snodes[n->kid0 + k]; if (!s_cond(kn)) continue; float a2, b2; s_measure(n->kid0 + k, aw, ah, &a2, &b2); s_lay(n->kid0 + k, ix, iy, a2, rh); ix += a2; }
			}
			continue;
		}
		if (n->idle == 3) {           /* hbox box_wrap: a repetition that doesn't fit starts a new row */
			float rw = 0, rh = 0;
			for (int k = 0; k < n->nkids; k++) if (s_cond(&snodes[n->kid0 + k])) { float a2, b2; s_measure(n->kid0 + k, aw, ah, &a2, &b2); rw += a2; if (b2 > rh) rh = b2; }
			if (i && wx + sp + rw > aw) { wy += wrow + sp; wx = 0; wrow = 0; } else if (i) wx += sp;
			for (int k = 0; k < n->nkids; k++) {
				SNode *kn = &snodes[n->kid0 + k]; if (!s_cond(kn)) continue;
				float a2, b2; s_measure(n->kid0 + k, aw, ah, &a2, &b2);
				if (lay) s_lay(n->kid0 + k, x + wx, y + wy, a2, rh);
				wx += a2;
			}
			if (rh > wrow) wrow = rh; if (wx > w) w = wx; h = wy + wrow;
			continue;
		}
		for (int k = 0; k < n->nkids; k++) {
			SNode *kn = &snodes[n->kid0 + k];
			if (!s_cond(kn)) continue;
			s_measure(n->kid0 + k, aw, ah, &cw, &ch);
			if (n->idle == 1) { if (!first) ih += sp; if (lay) s_lay(n->kid0 + k, x, y + h + ih, aw, ch); ih += ch; if (cw > iw) iw = cw; }
			else if (n->idle == 2) { if (!first) iw += sp; if (lay) s_lay(n->kid0 + k, x + w + iw, y, cw, ah); iw += cw; if (ch > ih) ih = ch; }
			else { if (lay) s_lay(n->kid0 + k, x, y, aw, ah); if (cw > iw) iw = cw; if (ch > ih) ih = ch; }
			first = 0;
		}
		if (n->idle == 1) { h += ih; if (iw > w) w = iw; }
		else if (n->idle == 2) { w += iw; if (ih > h) h = ih; }
		else { if (iw > w) w = iw; if (ih > h) h = ih; }
	}
	vars[var] = ov; var_str[var] = (unsigned char)of; s_key = okey; s_nl = onl; s_nfor--;
	if (ow) { *ow = w; *oh = h; }
}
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
/* the font of a text node: 0 menus, 1 names, 2 + k = the FMAP font the text's leading {=style} / {font} tags chose */
static int s_font(const SNode *n) {
	if (n->font >= 2 && n->font - 2 < nsfmap) { int f = sfmap[n->font - 2]; if (f >= 0 && f < MAXFONT && fonts[f].n) return fsz(f); }
	return n->font ? FN : FU;
}
/* s_measure is memoized per screen pass: a node's size depends only on the node, its loop repetition (s_key), the
 * room offered and s_raw while one pass runs (values change only between passes). Without it every box measured its
 * whole subtree again at each level of nesting (a chat row's text was wrapped dozens of times per frame). Not used
 * inside a box_wrap flow (measuring a `for` there advances the flow) nor for E_MEASURE's synthetic screens. */
#define S_MC_N 4096
typedef struct { unsigned gen; int ni, key; float aw, ah, w, h; short raw, dep; } SMemo;
static SMemo *s_mc;
/* s_mdep: the size being measured depends on the offered height (set by s_measure_calc, or by any child's). Most rows
 * (texts, boxes of texts, pictures) don't: their memo entry then serves any offered height (a vbox measures a child
 * in its own height, then lays it out in the child's height). */
static int s_mdep;
static int s_plain(int v) { return v == S_NONE || (v < S_DYN && v <= S_FRAC / 2); }
static void s_measure_calc(int ni, float aw, float ah, float *ow, float *oh);
static void s_measure(int ni, float aw, float ah, float *ow, float *oh) {
	fc.meas++;
	int outer = s_mdep;
	if (!s_mc_on || s_mc_off || s_flow.on || !s_mc || (debug_flags & 0x10000)) { s_mdep = 0; s_measure_calc(ni, aw, ah, ow, oh); s_mdep |= outer; return; }
	union { float f; unsigned u; } A = { aw };
	unsigned hsh = ((unsigned)ni * 0x9E3779B1u ^ (unsigned)s_key * 0x85EBCA77u ^ A.u * 0xC2B2AE3Du ^ (unsigned)s_raw) * 0x165667B1u;
	unsigned h0 = hsh >> 20, slot = h0 + 15;
	for (int p = 0; p < 16; p++) {
		SMemo *m = &s_mc[(h0 + p) & (S_MC_N - 1)];
		if (m->gen != s_mc_gen) { slot = h0 + p; break; }
		if (m->ni == ni && m->key == s_key && m->aw == aw && (!m->dep || m->ah == ah) && m->raw == s_raw) { *ow = m->w; *oh = m->h; s_mdep = outer | m->dep; return; }
	}
	int key = s_key, raw = s_raw;
	s_mdep = 0;
	s_measure_calc(ni, aw, ah, ow, oh);
	SMemo *m = &s_mc[slot & (S_MC_N - 1)];
	m->gen = s_mc_gen; m->ni = ni; m->key = key; m->aw = aw; m->ah = ah; m->raw = (short)raw; m->dep = (short)(s_mdep != 0); m->w = *ow; m->h = *oh;
	s_mdep |= outer;
}
static void s_measure_calc(int ni, float aw, float ah, float *ow, float *oh) {
	SNode *n = &snodes[ni];
	fc.mcalc++;
	{	/* own use of the offered height (children add theirs through s_measure) */
		int t = n->type, safe = t == T_TEXT || t == T_TEXTBUTTON || t == T_INPUT || t == T_VBOX || t == T_HBOX || t == T_GRID || t == T_FRAME || t == T_BUTTON
		                      || t == T_IMAGE || t == T_IMAGEBUTTON || t == T_IMAGEMAP || t == T_HOTSPOT || t == T_FOR;
		if (!safe || !s_plain(n->h) || !s_plain(n->ymax) || !s_plain(n->ymin) || n->yfill || (sxs && sxs[ni].atl >= 0)) s_mdep = 1;
	}
	float w = 0, h = 0, sp = n->spacing == S_NONE ? 0 : sv(n->spacing, 0, 0), one_line_h = 0; int one_line = 0;
	float maxw = n->xmax != S_NONE ? sv(n->xmax, aw, aw) : aw, paw = aw, pah = ah;
	if (n->type == T_FRAME || n->type == T_BUTTON || n->type == T_VBOX || n->type == T_HBOX || n->type == T_GRID || n->type == T_FIXED) {
		/* Ren'Py renders a container's children inside its own xsize / ysize (and maximum), not the room it is offered */
		if (n->w != S_NONE) aw = sv(n->w, paw, aw); else if (n->xmax != S_NONE && maxw < aw) aw = maxw;
		if (n->h != S_NONE) ah = sv(n->h, pah, ah); else if (n->ymax != S_NONE && sv(n->ymax, pah, ah) < ah) ah = sv(n->ymax, pah, ah);
	}
	switch (n->type) {
	case T_TEXT: case T_TEXTBUTTON: case T_INPUT: {
		float px = s_pad(n->padx, n->type == T_TEXTBUTTON ? 4 : 0), py = s_pad(n->pady, n->type == T_TEXTBUTTON ? 1 : 0);   /* a label: its window's padding */
		const char *a[MAXLINES], *b[MAXLINES]; const char *t = s_text(n); int fi = s_font(n), lh = fonts[fi].lineh + s_x(n)->lead;
		if (n->type == T_INPUT && !*t) t = "_";
		if (n->w != S_NONE) maxw = sv(n->w, aw, aw);     /* xsize = xminimum + xmaximum: Ren'Py wraps the text at it */
		if (maxw > SCR_W - 8) maxw = SCR_W - 8;
		if (s_x(n)->trunc) t = s_trunc(t, fi, maxw - 2 * px - s_x(n)->pdr);
		int lws[MAXLINES], nl = text_lay(fi, t, (int)(maxw - 2 * px - s_x(n)->pdr) > 8 ? (int)(maxw - 2 * px - s_x(n)->pdr) : 8, a, b, lws);
		for (int i = 0; i < nl; i++) { int lw = lws[i]; if (lw > w) w = lw; }
		h = (nl ? nl : 1) * lh + (nl > 1 ? (nl - 1) * s_x(n)->lsp : 0); w += 2 * px + s_x(n)->pdr; h += 2 * py + s_x(n)->pdb;   /* line_spacing: between lines only */
		if (n->type == T_TEXTBUTTON && nl <= 1) { one_line = 1; one_line_h = h; }
		if (n->type == T_TEXTBUTTON && n->bg >= 0 && s_file_ok(n->bg) && files[n->bg].kind == 0) { if (files[n->bg].ow > w) w = files[n->bg].ow; if (files[n->bg].oh > h) h = files[n->bg].oh; }
		break; }
	case T_IMAGE: case T_IMAGEBUTTON: case T_IMAGEMAP: {
		int f = s_file_ok(s_img(ni)) ? s_img(ni) : n->hover;
		if (s_file_ok(f) && files[f].kind == 7) f = ent_file(f);          /* run-time switch: the picture it shows now */
		/* kind 6: an animated `image x:` ATL block (frame loop) has its own size like a picture (PIG's shuffling die
		 * `add "shuffle" zoom 0.3` filled the screen); movies (5) keep taking the area (main-menu backgrounds) */
		if (s_file_ok(f) && (files[f].kind == 0 || files[f].kind == 9 || files[f].kind == 10 || files[f].kind == 11 || (files[f].kind == 6 && files[f].ow > 0))) { w = files[f].ow; h = files[f].oh; }
		else if (s_file_ok(f) && files[f].kind == 8) { char tb[160]; dyn_text(&files[f], tb, sizeof tb, &w, &h); }
		else if (s_file_ok(f)) { w = aw; h = ah; s_mdep = 1; }
		break; }
	case T_HOTSPOT: w = n->hw; h = n->hh; break;
	case T_BAR: {          /* Ren'Py: a bar takes the room it is offered, up to its maximum */
		int vert = sxs && (sxs[ni].bflags & 1);
		w = maxw; h = n->ymax != S_NONE ? (sv(n->ymax, ah, ah) < ah ? sv(n->ymax, ah, ah) : ah) : vert ? ah : 6;
		break; }
	case T_VBOX: case T_HBOX: {
		int first = 1;
		if (s_wraps(n)) { s_wrap_box(ni, 0, 0, 0, aw, ah, &w, &h); break; }
		for (int k = 0; k < n->nkids; k++) {
			if (!s_cond(&snodes[n->kid0 + k]) || snodes[n->kid0 + k].type == T_TIMER || snodes[n->kid0 + k].type == T_KEY) continue;
			float cw, ch, rem = n->type == T_HBOX ? aw - w - (first ? 0 : sp) : aw; if (rem < 0) rem = 0;
			s_measure(n->kid0 + k, rem, ah, &cw, &ch);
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
		/* Ren'Py: a frame / button whose block makes other than exactly one child wraps them in a Fixed, and a Fixed
		 * takes all the room it is offered */
		int nk = 0; for (int k = 0; k < n->nkids && nk < 2; k++) if (s_cond(&snodes[n->kid0 + k])) nk++;
		if (nk != 1) { w = aw; h = ah; s_mdep = 1; }
		else {          /* one child: the window is the child's size (its position only places it inside) */
			const SExt *pe = s_x(n);
			for (int k = 0; k < n->nkids; k++) if (s_cond(&snodes[n->kid0 + k])) {
				s_measure(n->kid0 + k, aw - 2 * px - pe->pdr, ah - 2 * py - pe->pdb, &w, &h);
				const SNode *kn = &snodes[n->kid0 + k];
				if (kn->type == T_TEXT && h < 1.5f * fonts[s_font(kn)].lineh) one_line = 1;
				break;
			}
			w += 2 * px + pe->pdr; h += 2 * py + pe->pdb;
			if (one_line) one_line_h = h;
		}
		if (n->type == T_BUTTON && n->bg >= 0 && s_file_ok(n->bg) && files[n->bg].kind == 0) { if (files[n->bg].ow > w) w = files[n->bg].ow; if (files[n->bg].oh > h) h = files[n->bg].oh; }
		break; }
	case T_FIXED: {
		w = aw; h = ah;
		int fit = sxs ? sxs[ni].fit : 0;
		if (fit) { float kw, kh; s_kids_extent(n, aw, ah, &kw, &kh); if (fit & 1) w = kw; if (fit & 2) h = kh; }
		break; }
	case T_FOR: s_for(ni, 0, 0, 0, aw, ah, &w, &h); break;
	default: break;
	}
	aw = paw; ah = pah;
	if (n->w != S_NONE) w = sv(n->w, aw, w);
	if (n->h != S_NONE) h = sv(n->h, ah, h);
	if (n->type == T_IMAGE && (s_x(n)->fit & 12) && (n->w != S_NONE || n->h != S_NONE)) {   /* fit contain / scale-down */
		int f = s_img(ni); if (s_file_ok(f) && files[f].kind == 7) f = ent_file(f);
		if (s_file_ok(f) && files[f].ow > 0 && files[f].oh > 0) {
			float ow = files[f].ow, oh = files[f].oh, k = n->w != S_NONE ? w / ow : h / oh;
			if (n->w != S_NONE && n->h != S_NONE && h / oh < k) k = h / oh;
			if ((s_x(n)->fit & 8) && k > 1) k = 1;
			w = ow * k; h = oh * k;
		}
	}
	/* the PSP's fonts are bigger than the game's at screen scale (readability): a frame / button that holds one line
	 * of text and was sized for it at the game's scale (ysize) grows to the line, else its text runs out below */
	if (one_line && h < one_line_h) h = one_line_h;
	if (n->xfill) w = aw;
	if (n->yfill) h = ah;
	if (n->xmin != S_NONE && w < sv(n->xmin, aw, 0)) w = sv(n->xmin, aw, 0);
	if (n->ymin != S_NONE && h < sv(n->ymin, ah, 0)) h = sv(n->ymin, ah, 0);
	if (n->type != T_TEXT && n->type != T_TEXTBUTTON && n->xmax != S_NONE && w > maxw) w = maxw;
	if (n->ymax != S_NONE && h > sv(n->ymax, ah, h)) h = sv(n->ymax, ah, h);
	if (!s_raw && sxs && sxs[ni].atl >= 0) {            /* a transform: zoom, and a rotated node takes its rotated box */
		AtlState a; atl_eval(sxs[ni].atl, s_t0, w, h, &a);
		float cr[4]; if (s_crop_rect(&a, w, h, cr)) { w = cr[2]; h = cr[3]; }
		float z = a.v[AP_ZOOM]; if (z > 0 && z != 1) { w *= z; h *= z; }
		float r = a.v[AP_ROT] * 3.14159265f / 180, c = fabsf(cosf(r)), sn = fabsf(sinf(r));
		if (r != 0) { (void)c; (void)sn; float d = sqrtf(w * w + h * h); w = h = d; }      /* Ren'Py's rotate_pad: the diagonal, square */
	}
	*ow = w; *oh = h;
}

static int s_draw_on;            /* 0: layout/collect pass, 1: draw pass */
static int s_scis[4] = { 0, 0, 0, 0 };     /* the current clip (x, y, w, h; w 0 = whole screen) */
/* clip to (x, y, w, h) inside the current clip */
static void s_scissor(float x, float y, float w, float h) {
	int cx = s_scis[2] ? s_scis[0] : 0, cy = s_scis[2] ? s_scis[1] : 0, cw = s_scis[2] ? s_scis[2] : SCR_W, ch = s_scis[2] ? s_scis[3] : SCR_H;
	int x0 = (int)x > cx ? (int)x : cx, y0 = (int)y > cy ? (int)y : cy, x1 = (int)(x + w) < cx + cw ? (int)(x + w) : cx + cw, y1 = (int)(y + h) < cy + ch ? (int)(y + h) : cy + ch;
	if (x1 < x0) x1 = x0; if (y1 < y0) y1 = y0;
	s_scis[0] = x0; s_scis[1] = y0; s_scis[2] = x1 - x0 > 0 ? x1 - x0 : 1; s_scis[3] = y1 - y0 > 0 ? y1 - y0 : 1;
	sceGuScissor(s_scis[0], s_scis[1], s_scis[2], s_scis[3]);
}
static unsigned s_now;
static int s_imap = -1; static float s_imx, s_imy;
static int s_fire = -1;          /* timer action that came due in this pass */
static int s_timer_pending;      /* a shown screen has a timer still to fire (the softlock guard waits for it) */

static void s_lay(int ni, float ax, float ay, float aw, float ah);
static void s_lay_kids_fixed(const SNode *n, float x, float y, float w, float h) {
	for (int k = 0; k < n->nkids; k++) s_lay(n->kid0 + k, x, y, w, h);
}
/* side "c r b" (EXT 63: child k's position in bits 4k: 1 tl 2 t 3 tr 4 l 5 c 6 r 7 bl 8 b 9 br): Ren'Py Side - the
 * left / right columns are as wide as their widest child, the top / bottom rows as high as their highest, the centre
 * takes the rest; top / bottom children get the centre's width, left / right ones its height */
static int s_ext_get(int ni, int key, int dflt);
static int s_lay_side(int ni, const SNode *n, float x, float y, float w, float h) {
	int code = s_ext_get(ni, 63, -1); if (code < 0) return 0;
	float lw = 0, rw = 0, th = 0, bh = 0;
	for (int k = 0; k < n->nkids && k < 7; k++) {
		int p = (code >> (4 * k)) & 15; if (p == 5 || !p || !s_cond(&snodes[n->kid0 + k])) continue;
		float cw, ch; s_measure(n->kid0 + k, w, h, &cw, &ch);
		if (p == 1 || p == 4 || p == 7) { if (cw > lw) lw = cw; }
		if (p == 3 || p == 6 || p == 9) { if (cw > rw) rw = cw; }
		if (p >= 1 && p <= 3) { if (ch > th) th = ch; }
		if (p >= 7) { if (ch > bh) bh = ch; }
	}
	float cw = w - lw - rw, ch = h - th - bh; if (cw < 0) cw = 0; if (ch < 0) ch = 0;
	float xs[3] = { x, x + lw, x + lw + cw }, ws[3] = { lw, cw, rw }, ys[3] = { y, y + th, y + th + ch }, hs[3] = { th, ch, bh };
	for (int k = 0; k < n->nkids; k++) {
		int p = k < 7 ? (code >> (4 * k)) & 15 : 0; if (!p) continue;      /* (no position: not shown, as Ren'Py) */
		int c = (p - 1) % 3, r = (p - 1) / 3;
		s_lay(n->kid0 + k, xs[c], ys[r], ws[c], hs[r]);
	}
	return 1;
}
static float s_lay_h;            /* height of the node being drawn (text yalign) */
static float s_rot_req;          /* rotation (degrees) the next s_lay_node applies to itself */
static float s_text_wrapw;      /* a plain text's wrap width: the width its layout offered (as s_measure), 0 = its box */
/* a text taller than the fixed-height box it sits in (our fonts are relatively bigger than the game's, so it wraps
 * into more lines than the game's did): only the lines that fit are drawn, the last one cut with "..." (it ran over
 * the rows below) */
static int s_text_fit;
static void s_text_draw(const SNode *n, float x, float y, float w, float px, float py, unsigned col) {
	const char *a[MAXLINES], *b[MAXLINES]; const char *t = s_text(n); int fi = s_font(n);
	float maxw = (n->xmax != S_NONE ? sv(n->xmax, w, w) : w) - 2 * px;
	if (maxw < w - 2 * px) maxw = w - 2 * px;
	if (s_text_wrapw > 0) maxw = s_text_wrapw - 2 * px - s_x(n)->pdr;
	if (maxw > SCR_W - 8) maxw = SCR_W - 8;                  /* never wider than the screen: wrapped narrower */
	if (s_x(n)->trunc) t = s_trunc(t, fi, w - 2 * px - s_x(n)->pdr);
	{ const Glyph *sg = glyph(&fonts[fi], ' '); wrap_slack = s_text_wrapw > 0 ? 0 : (int)(glyph_adv(&fonts[fi], sg, NULL) + 0.5f); }   /* (a box re-wrapped at its own width: greedy) */
	int lws[MAXLINES], nl = text_lay(fi, t, maxw > 8 ? (int)maxw : 8, a, b, lws); wrap_slack = 0;
	const SExt *e = s_x(n); int lh = fonts[fi].lineh + e->lead, cut = -1;
	if (s_text_fit && nl > 1 && !(t == say_buf && s_say_node(n))) {
		int maxl = (int)((s_lay_h - 2 * py + e->lsp) / (lh + e->lsp)); if (maxl < 1) maxl = 1;
		if (nl > maxl) {
			nl = maxl; cut = nl - 1;
			a[cut] = s_trunc(a[cut], fi, maxw); b[cut] = a[cut] + strlen(a[cut]); lws[cut] = text_w(&fonts[fi], a[cut], b[cut]);
			fc_cut++;
		}
	}
	s_text_fit = 0;
	float bw = 0, bh = nl * lh + (nl > 1 ? (nl - 1) * e->lsp : 0);
	for (int i = 0; i < nl; i++) { float lw = lws[i]; if (lw > bw) bw = lw; }
	float tx = x + px, ty = y + py;
	/* the cut line runs to the wrap width, which can be wider than the node was laid out (its widest wrapped line):
	 * keep the drawn block where the node's own anchor put it (a centred text stays centred, not shifted right) */
	if (cut >= 0 && e->txa < 0 && bw > w - 2 * px && w > 0) {
		float af = sv(n->xanchor, w, 0) / w; if (af < 0) af = 0; if (af > 1) af = 1;
		tx -= (bw - (w - 2 * px)) * af;
	}
	if (e->txa >= 0) tx += (w - 2 * px - bw) * e->txa / 1000.f;              /* the text's own xalign / yalign in its box */

	if (e->tya >= 0 && s_lay_h > 0) ty += (s_lay_h - 2 * py - bh) * e->tya / 1000.f;
	tx += e->txo; ty += e->tyo;                                                /* the text style's own offsets */
	if (!n->action && g_rot == 0) {       /* on-screen guard: a text block past an edge slides back inside (not in a rotated box) */
		if (tx + bw > SCR_W - 4) tx = SCR_W - 4 - bw;
		if (tx < 4) tx = 4;
		if (s_vp_cur < 0) {           /* (not in a viewport: scrolled content is cut by the viewport, as in Ren'Py; sliding
		                               * a message that runs past the bottom drew it over the rows above) */
			if (ty + bh > SCR_H - 2 && bh < SCR_H - 4) ty = SCR_H - 2 - bh;
			if (ty < 2) ty = 2;
		}
	}
	int keep = txr_prio; if (n->action) txr_prio = 0;          /* button labels are not free text */
	/* the 1 px black shadow helps light text on busy pictures; on dark text it only thickens the strokes (Ren'Py draws
	 * none unless the style asks) */
	int shd = ((col & 255) + 2 * ((col >> 8) & 255) + ((col >> 16) & 255)) / 4 >= 110;
	int ol_keep = text_outline; unsigned olc_keep = text_outline_col;
	if (e->ol > 0) { shd = 1; text_outline = e->ol; text_outline_col = (unsigned)e->olc; }    /* the style's own outline */
	else if (e->ol < 0) shd = 0;                                                             /* `outlines []` */
	const char *lim = NULL;
	if (t == say_buf && s_say_node(n)) { if (e->scps > 0) say_cps_over = e->scps; lim = state == ST_SAY ? say_lim() : say_buf + strlen(say_buf); }   /* the line types out */
	for (int i = 0; i < nl; i++) {
		if (lim && a[i] >= lim) break;
		float lx = tx; if (e->talign > 0) lx += (bw - lws[i]) * e->talign / 1000.f;
		draw_line(fi, lx, ty + i * (lh + e->lsp) + e->lead, t, a[i], lim && b[i] > lim ? lim : b[i], col, shd);      /* line_leading: space above every line */
		(void)cut;
	}
	text_outline = ol_keep; text_outline_col = olc_keep;
	txr_prio = keep;
}

static void s_lay_node(int ni, float ax, float ay, float aw, float ah);
/* a node with a transform (`at`): its ATL state now (from the screen's show time) sets alpha, rotation and offsets
 * for everything drawn under it */
static void s_lay(int ni, float ax, float ay, float aw, float ah) {
	if (!sxs || sxs[ni].atl < 0 || !s_cond(&snodes[ni])) { s_lay_node(ni, ax, ay, aw, ah); return; }
	float w, h; s_raw = 1; s_measure(ni, aw, ah, &w, &h); s_raw = 0;
	AtlState a; atl_pos_unset = 1; atl_eval(sxs[ni].atl, s_t0, w, h, &a); atl_pos_unset = 0;
	float opr[4]; memcpy(opr, s_pos_req, sizeof opr); unsigned char oprel[4]; memcpy(oprel, s_pos_rel, 4);
	{ static const int k[4] = { AP_XPOS, AP_YPOS, AP_XANCHOR, AP_YANCHOR }; for (int q = 0; q < 4; q++) { s_pos_req[q] = a.v[k[q]]; s_pos_rel[q] = a.rel[k[q]]; } }
	float oa = g_alpha, orot = g_rot, ocx = g_rcx, ocy = g_rcy;
	g_alpha *= a.v[AP_ALPHA] < 0 ? 0 : a.v[AP_ALPHA] > 1 ? 1 : a.v[AP_ALPHA];
	s_rot_req = a.v[AP_ROT];
	float cr[4]; int ocn = s_crop_node; float ocf[4]; memcpy(ocf, s_crop_f, sizeof ocf);
	if (s_crop_rect(&a, w, h, cr)) { s_crop_node = ni; s_crop_f[0] = cr[0] / w; s_crop_f[1] = cr[1] / h; s_crop_f[2] = cr[2] / w; s_crop_f[3] = cr[3] / h; }
	s_lay_node(ni, ax + atl_px(&a, AP_XOFF), ay + atl_px(&a, AP_YOFF), aw, ah);
	s_crop_node = ocn; memcpy(s_crop_f, ocf, sizeof ocf);
	memcpy(s_pos_req, opr, sizeof opr); memcpy(s_pos_rel, oprel, 4);
	g_alpha = oa; g_rot = orot; g_rcx = ocx; g_rcy = ocy; s_rot_req = 0;
}
/* CaptureFocus(name) keeps the focused button's rect; `nearrect: focus name` lays its child next to it (Ren'Py:
 * preferred side, else the opposite one; clamped on screen); no rect = nothing shown */
typedef struct { int name; float x, y, w, h; } SCap;
static SCap s_caps[8]; static int s_ncap;
static int s_foc_index(void);
static void s_capture(int name, int on) {
	int k = 0; while (k < s_ncap && s_caps[k].name != name) k++;
	if (!on) { if (k < s_ncap) s_caps[k] = s_caps[--s_ncap]; return; }
	int i = s_foc_index(); if (i < 0) return;
	if (k == s_ncap) { if (s_ncap == 8) k = 7; else s_ncap++; }
	s_caps[k].name = name; s_caps[k].x = sfoc[i].x; s_caps[k].y = sfoc[i].y; s_caps[k].w = sfoc[i].w; s_caps[k].h = sfoc[i].h;
}
static int s_ext_get(int ni, int key, int dflt) {
	for (int o = snodes[ni].ext; o >= 0 && o + 1 < nsext && sext[o]; o += 2) if (sext[o] == key) return sext[o + 1];
	return dflt;
}
static void s_lay_node(int ni, float ax, float ay, float aw, float ah);
static int s_near_lay(int ni, const SNode *n) {
	int nm = s_ext_get(ni, 61, -1); if (nm < 0) return 0;
	int k = 0; while (k < s_ncap && s_caps[k].name != nm) k++;
	if (k == s_ncap) return 1;
	const SCap *r = &s_caps[k];
	int se = s_ext_get(ni, 62, -1), sf = 0, sv_ = se >= 0 ? eval_v(se, &sf) : -1;
	const char *side = se >= 0 && sf == VT_STR ? S_(sv_) : "bottom";
	float cw = 0, ch = 0;
	for (int j = 0; j < n->nkids; j++) if (s_cond(&snodes[n->kid0 + j])) { s_measure(n->kid0 + j, SCR_W, SCR_H, &cw, &ch); break; }
	float px = r->x, py = r->y + r->h;
	if (!strcmp(side, "left") || !strcmp(side, "right")) {
		int left = !strcmp(side, "left");
		if (left && r->x - cw < 0 && r->x + r->w + cw <= SCR_W) left = 0;
		else if (!left && r->x + r->w + cw > SCR_W && r->x - cw >= 0) left = 1;
		px = left ? r->x - cw : r->x + r->w; py = r->y;
	} else {
		int top = !strcmp(side, "top");
		if (top && r->y - ch < 0 && r->y + r->h + ch <= SCR_H) top = 0;
		else if (!top && r->y + r->h + ch > SCR_H && r->y - ch >= 0) top = 1;
		py = top ? r->y - ch : r->y + r->h;
	}
	if (px + cw > SCR_W) px = SCR_W - cw; if (px < 0) px = 0;
	if (py + ch > SCR_H) py = SCR_H - ch; if (py < 0) py = 0;
	for (int j = 0; j < n->nkids; j++) s_lay_node(n->kid0 + j, px, py, cw, ch);
	return 1;
}
static float s_box_aw;           /* a vbox's offered width for the child being laid out (Ren'Py wraps texts in it) */
static void s_lay_node(int ni, float ax, float ay, float aw, float ah) {
	SNode *n = &snodes[ni];
	fc.nodes++;
	float boxaw = s_box_aw; s_box_aw = 0;
	if (!s_cond(n)) { if (n->type == T_TIMER) s_timer_t0[ni] = s_now; return; }
	float w, h; s_measure(ni, aw, ah, &w, &h);
	int tfit = 0;
	if ((n->type == T_TEXT || n->type == T_TEXTBUTTON || n->type == T_INPUT) && ah > 0 && h > ah + 1 && !s_flow.on && !(debug_flags & 0x40000)) {
		int fi = s_font(n);
		if (ah >= fonts[fi].lineh * 0.8f) { h = ah; tfit = 1; }      /* (laid out in the box's height; s_text_draw cuts) */
	}
	float x, y;
	if (n->type == T_HOTSPOT) { x = s_imx + n->hx; y = s_imy + n->hy; }
	else {
		float xp = sv(n->xpos, aw, 0), yp = sv(n->ypos, ah, 0), xa = sv(n->xanchor, w, 0), ya = sv(n->yanchor, h, 0);
		if (!isnan(s_pos_req[0])) xp = s_pos_rel[0] ? s_pos_req[0] * aw : s_pos_req[0];     /* the node's own transform places it */
		if (!isnan(s_pos_req[1])) yp = s_pos_rel[1] ? s_pos_req[1] * ah : s_pos_req[1];
		if (!isnan(s_pos_req[2])) xa = s_pos_rel[2] ? s_pos_req[2] * w : s_pos_req[2];
		if (!isnan(s_pos_req[3])) ya = s_pos_rel[3] ? s_pos_req[3] * h : s_pos_req[3];
		for (int q = 0; q < 4; q++) s_pos_req[q] = NAN;          /* (its children place themselves) */
		x = ax + xp - xa + sv(n->xoff, aw, 0);
		y = ay + yp - ya + sv(n->yoff, ah, 0);
		/* our text is relatively bigger than the game's: a box that now pokes out of the screen is moved back in */
		if ((n->type == T_VBOX || n->type == T_HBOX || n->type == T_GRID || n->type == T_FRAME) && w <= SCR_W && s_rot_req == 0 && g_rot == 0) {   /* (not a rotated box: its padded square pokes out by design) */
			if (x < 2) x = 2; else if (x + w > SCR_W - 2) x = SCR_W - 2 - w;
		}
	}
	if (s_rot_req != 0) {          /* rotated: drawn unrotated around the centre of its rotated box, then turned */
		float cx = x + w / 2, cy = y + h / 2, uw, uh; s_raw = 1; s_measure(ni, aw, ah, &uw, &uh); s_raw = 0;
		g_rot += s_rot_req * 3.14159265f / 180; g_rcx = cx; g_rcy = cy; s_rot_req = 0;
		x = cx - uw / 2; y = cy - uh / 2; w = uw; h = uh;
	}
	/* draw pass inside a viewport: a node wholly outside the visible band draws nothing (clipped anyway); skipped with
	 * its subtree (the layout pass still visits every row: focus, timers) */
	if (s_draw_on && s_vp_cur >= 0 && g_rot == 0 && !(debug_flags & 0x20000) && n->type != T_TIMER && n->type != T_KEY && !(sxs && sxs[ni].vp)
	    && (y + h < s_vp_y - 16 || y > s_vp_y + s_vp_h + 16)) { fc.culled++; return; }
	int foc = s_focusable(n), sens = foc || n->sensitive >= 0 ? s_sensitive(n) : 1;   /* disabled buttons drawn dim */
	if (!s_draw_on) {
		if (foc && sens && nsfoc < MAXFOC) {
			/* the same button at the same place in an earlier screen (a called screen that `use`s the shown one): the
			 * copy on top replaces it (its focus box is the one seen; the one below is covered) */
			SFoc *f = NULL;
			for (int j = 0; j < s_pass_first && j < nsfoc; j++) {
				SFoc *o = &sfoc[j];
				if (o->scr != s_pass_scr && fabsf(o->x - x) < 1 && fabsf(o->y - y) < 1 && fabsf(o->w - w) < 1 && fabsf(o->h - h) < 1 && snodes[o->node].type == n->type) {
					if (o->node == scr_focus && o->key == scr_focus_key) { scr_focus = ni; scr_focus_key = s_key; }
					f = o; break;
				}
			}
			if (!f) f = &sfoc[nsfoc++];
			f->node = ni; f->imap = s_imap; f->scr = s_pass_scr; f->x = x; f->y = y; f->w = w; f->h = h;
			f->vp = s_vp_cur; f->vy = s_vp_y; f->vh = s_vp_h; f->grp = s_vp_top >= 0 ? (s_vcanon ? s_vcanon[s_vp_top] : s_vp_top) : -1;
			f->key = s_key; f->nl = s_nl < 2 ? s_nl : 2; for (int q = 0; q < f->nl; q++) { f->lv[q] = s_lv[q]; f->lval[q] = s_lval[q]; f->lf[q] = s_lf[q]; }
		}
		if (n->type == T_TIMER && n->timer >= 0 && s_timer_t0[ni] != 0xFFFFFFFFu) s_timer_pending = 1;
		if (n->type == T_TIMER && n->timer >= 0 && s_fire < 0 && s_timer_t0[ni] != 0xFFFFFFFFu) {     /* a one-shot timer that fired stays done */
			int tf, ms = eval_v(n->timer, &tf); if (tf == VT_FLT) ms = (int)vf(ms, tf);      /* run-time delays are floats (seconds * 1000) */
			if (s_timer_t0[ni] < s_t0) s_timer_t0[ni] = s_t0;
			if (s_now - s_timer_t0[ni] >= (unsigned)(ms > 0 ? ms : 0)) { s_fire = n->action; s_fire_ms = ms; s_fire_node = ni; s_fire_rep = n->repeat; s_fire_scr = s_pass_scr; s_timer_t0[ni] = n->repeat ? s_now : 0xFFFFFFFFu; }
		}
	}
	int focused = foc && ni == scr_focus && s_key == scr_focus_key && s_draw_on && state != ST_INPUT;     /* (no focus box round the field being typed in)  */
	int sel = (foc || n->selected >= 0) && s_draw_on ? s_selected(n) : 0;
	switch (n->type) {
	case T_IMAGE:
		if (s_draw_on && s_crop_node == ni && s_file_ok(s_img(ni)) && files[s_img(ni)].kind <= 1) {   /* cropped: that part of the picture */
			FileRec *cf = &files[s_img(ni)];
			s_draw_part(s_img(ni), s_crop_f[0] * cf->ow, s_crop_f[1] * cf->oh, s_crop_f[2] * cf->ow, s_crop_f[3] * cf->oh, x, y, w, h, 0xFFFFFFFF);
		} else if (s_draw_on && s_crop_node == ni && s_file_ok(s_img(ni)) && s_crop_f[2] > 0 && s_crop_f[3] > 0) {
			/* a cropped group / switch: drawn whole, clipped to the crop (inside the current clip) */
			float fw = w / s_crop_f[2], fh = h / s_crop_f[3];
			int ox = s_scis[0], oy = s_scis[1], ow_ = s_scis[2], oh_ = s_scis[3];
			s_scissor(x, y, w, h);
			s_draw_file(s_img(ni), x - s_crop_f[0] * fw, y - s_crop_f[1] * fh, fw, fh, 0xFFFFFFFF);
			s_scis[0] = ox; s_scis[1] = oy; s_scis[2] = ow_; s_scis[3] = oh_;
			if (ow_) sceGuScissor(ox, oy, ow_, oh_); else sceGuScissor(0, 0, SCR_W, SCR_H);
		} else if (s_draw_on) s_draw_file(s_img(ni), x, y, w, h, 0xFFFFFFFF);
		break;
	case T_IMAGEBUTTON: case T_IMAGEMAP: {
		if (s_draw_on) {
			int f = n->type == T_IMAGEBUTTON ? s_img(ni) : n->idle, fh = n->type == T_IMAGEBUTTON ? s_imgx(ni, 1) : n->hover;
			if (n->type == T_IMAGEMAP && s_x(n)->gnd >= 0) f = s_x(n)->gnd;      /* the ground: hotspots draw the idle parts */
			else if (!sens && s_file_ok(n->insens)) f = n->insens;
			else if (n->type == T_IMAGEBUTTON && focused) f = sel && s_file_ok(n->shover) ? n->shover : s_file_ok(fh) ? fh : f;
			else if (sel && s_file_ok(n->sidle)) f = n->sidle;
			s_draw_file(f, x, y, w, h, 0xFFFFFFFF);       /* Ren'Py: no insensitive image = the idle one, undimmed */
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
			int gnd = s_x(m)->gnd >= 0;     /* a separate ground: an idle hotspot shows its part of the idle picture */
			int f = focused ? (sel && s_file_ok(m->shover) ? m->shover : m->hover) : sel ? (gnd && !s_file_ok(m->sidle) ? m->idle : m->sidle) : gnd ? m->idle : -1;
			if (!sens) f = s_file_ok(m->insens) ? m->insens : gnd ? m->idle : f;
			if (gnd && !s_file_ok(f)) f = m->idle;
			if (s_file_ok(f)) {
				float mw, mh; s_measure(s_imap, SCR_W, SCR_H, &mw, &mh);
				sceGuScissor((int)x, (int)y, (int)w, (int)h);
				s_draw_file(f, s_imx, s_imy, mw, mh, 0xFFFFFFFF);
				sceGuScissor(0, 0, SCR_W, SCR_H);
			}
		}
		break;
	case T_TEXT:
		s_lay_h = h - s_x(n)->pdb;
		if (s_draw_on) {          /* a label: its window background behind the text, padding around it */
			if (n->bg >= 0 && s_file_ok(n->bg)) s_draw_slot(n->bg, x, y, w, h, s_x(n), NAT_BG);
			/* an xsize (style / property) is the wrap width, as Ren'Py's Text: not the room the parent offers */
			s_text_wrapw = n->w != S_NONE ? sv(n->w, aw, aw) : n->xmax != S_NONE ? sv(n->xmax, aw, aw) : boxaw > aw ? boxaw : aw;
			unsigned tc = n->color ? (unsigned)n->color : 0xFFFFFFFF;
			if (s_x(n)->dcol >= 0) {       /* color <expression>: a "#rgb" / "#rrggbb" / "#rrggbbaa" string at run time */
				int f, v = eval_v(s_x(n)->dcol, &f);
				if (f == VT_INT) tc = (unsigned)v;      /* the player's own packed colour (an NVL entry's Character colour) */
				else if (f == VT_STR) { const char *c = S_(v); if (*c == '#') c++; unsigned long x = strtoul(c, NULL, 16); int l = strlen(c);
					if (l == 3) tc = 0xFF000000u | (x >> 8 & 15) * 17 | ((x >> 4 & 15) * 17) << 8 | ((x & 15) * 17) << 16;
					else if (l == 6) tc = 0xFF000000u | (x >> 16 & 255) | (x >> 8 & 255) << 8 | (x & 255) << 16;
					else if (l == 8) tc = (x >> 24 & 255) | (x >> 16 & 255) << 8 | (x >> 8 & 255) << 16 | (unsigned)(x & 255) << 24; }
			}
			s_text_fit = tfit; s_text_draw(n, x, y, w - s_x(n)->pdr, s_pad(n->padx, 0), s_pad(n->pady, 0), tc);
			s_text_wrapw = 0;
		}
		break;
	case T_INPUT:
		if (s_draw_on) { fill_rect(x, y + h - 1, w > 12 ? w : 12, 1, 0x80FFFFFF); s_lay_h = h; s_text_fit = tfit; s_text_draw(n, x, y, w, 0, 0, n->color ? (unsigned)n->color : 0xFFFFFFFF); }
		else if (n->text >= 0 && s_in_open < 0) {      /* the keyboard goes to the focused InputValue (Enable / Toggle) or a default-focus field once per show */
			int f, obj = eval_v(n->text, &f);
			if (f == VT_OBJ && in_focus_f == VT_OBJ && obj == in_focus) { s_in_open = ni; s_in_open_obj = obj; }
			else if (f == VT_OBJ && n->repeat && s_timer_t0[ni] != (s_t0 ^ 0x80000000u)) { s_timer_t0[ni] = s_t0 ^ 0x80000000u; s_in_open = ni; s_in_open_obj = obj; }
		}
		break;
	case T_TEXTBUTTON: case T_BUTTON: case T_FRAME: {
		if (s_draw_on) {
			const SExt *e = s_x(n);
			int bg = focused && n->hbg >= 0 ? n->hbg : n->bg;
			if (!sens && e->ibg >= 0) bg = e->ibg;
			else if (sel && focused && e->shbg >= 0) bg = e->shbg;
			else if (sel && e->sbg >= 0) bg = e->sbg;
			s_lay_h = h;
			int nb = bg == n->bg ? NAT_BG : bg == n->hbg ? NAT_HBG : bg == e->sbg ? NAT_SBG : bg == e->shbg ? NAT_SHBG : NAT_IBG;
			if (s_file_ok(bg)) s_draw_slot(bg, x, y, w, h, e, nb);
			else if (n->type == T_FRAME && n->bg != -2) fill_rect(x, y, w, h, 0xB0100C0C);
			if (focused && n->type != T_FRAME && !(n->hcolor && n->hcolor != n->color) && n->hbg < 0 && w * h < gw * gh * 0.5f) fill_rect(x, y, w, h, 0x50FFFFFF);
		}
		if (n->type == T_TEXTBUTTON) {
			if (s_draw_on) {
				unsigned col = n->color ? (unsigned)n->color : 0xFFD8D8D8;
				if (!sens) col = n->icolor ? (unsigned)n->icolor : 0x80A0A0A0;
				else if (sel && n->scolor) col = n->scolor;          /* selected_color covers selected_hover too (Ren'Py) */
				else if (focused) col = n->hcolor ? (unsigned)n->hcolor : 0xFFFFFFFF;
				s_lay_h = h - s_x(n)->pdb; s_text_fit = tfit; s_text_draw(n, x, y, w - s_x(n)->pdr, s_pad(n->padx, 4), s_pad(n->pady, 1), col | 0xFF000000);
			}
		} else {
			float px = s_pad(n->padx, n->type == T_FRAME ? 6 : 2), py = s_pad(n->pady, n->type == T_FRAME ? 6 : 2);
			s_lay_kids_fixed(n, x + px, y + py, w - 2 * px - s_x(n)->pdr, h - 2 * py - s_x(n)->pdb);
		}
		if (s_draw_on && sxs) {
			int sf = sel && sxs[ni].sfg >= 0, fg = sf ? sxs[ni].sfg : sxs[ni].fg;
			if (s_file_ok(fg)) s_draw_slot(fg, x, y, w, h, s_x(n), sf ? NAT_SFG : NAT_FG);
		}   /* foreground: over the children */
		break; }
	case T_FIXED:
		if (s_near_lay(ni, n)) break;
		if (sxs && sxs[ni].vp) {      /* viewport: children scrolled by s_vscroll, clipped to the box */
			float cw, ch; s_kids_extent(n, w, h, &cw, &ch);
			float mx = ch - h; if (mx < 0) mx = 0;
			int adj = 0, adjf = 0;
			if (sxs[ni].vadj >= 0) { adj = eval_v(sxs[ni].vadj, &adjf); if (adjf != VT_OBJ || !h_ok(adj, VT_OBJ)) adj = 0; }
			if (adj) s_vp_adjust(ni, adj, h, mx);
			s_vp_range[ni] = mx; s_vp_page[ni] = h; s_vp_seen[ni] = s_pass_no;
			s_vp_box[ni * 4] = x; s_vp_box[ni * 4 + 1] = y; s_vp_box[ni * 4 + 2] = w; s_vp_box[ni * 4 + 3] = h;
			if (SV(ni) > mx) SV(ni) = mx; if (SV(ni) < 0) SV(ni) = 0;
			int ov = s_vp_cur, otop = s_vp_top; float oy = s_vp_y, oh = s_vp_h; s_vp_cur = ni; s_vp_y = y; s_vp_h = h;
			if (s_vp_top < 0) s_vp_top = ni;
			int osc[4]; memcpy(osc, s_scis, sizeof osc);
			if (s_draw_on) s_scissor(x, y, w, h);      /* (x, y, width, height): this SDK's libpspgu */
			s_lay_kids_fixed(n, x, y - SV(ni), w, h > ch ? h : ch);
			if (s_draw_on) { memcpy(s_scis, osc, sizeof osc); if (s_scis[2]) sceGuScissor(s_scis[0], s_scis[1], s_scis[2], s_scis[3]); else sceGuScissor(0, 0, SCR_W, SCR_H); }
			s_vp_cur = ov; s_vp_y = oy; s_vp_h = oh; s_vp_top = otop;
		} else if (!s_lay_side(ni, n, x, y, w, h)) s_lay_kids_fixed(n, x, y, w, h);
		break;
	case T_FOR: s_for(ni, 1, x, y, w, h, NULL, NULL); break;
	case T_VBOX: case T_HBOX: {
		if (s_wraps(n)) { s_wrap_box(ni, 1, x, y, aw, ah, NULL, NULL); break; }
		float sp = n->spacing == S_NONE ? 0 : sv(n->spacing, 0, 0), c = n->type == T_VBOX ? y : x;
		for (int k = 0; k < n->nkids; k++) {
			SNode *kn = &snodes[n->kid0 + k];
			if (!s_cond(kn)) continue;
			if (kn->type == T_TIMER || kn->type == T_KEY) { s_lay(n->kid0 + k, x, y, w, h); continue; }
			float cw, ch, bw = n->type != T_VBOX ? (w - (c - x) > 0 ? w - (c - x) : 0) : n->w != S_NONE ? w : n->xmax != S_NONE && sv(n->xmax, aw, aw) < aw ? sv(n->xmax, aw, aw) : aw > w ? aw : w;   /* (an hbox renders each child in the width left) */
			s_measure(n->kid0 + k, bw, h, &cw, &ch);       /* (a vbox's children are rendered in the width it was offered) */
			if (n->type == T_VBOX) { s_box_aw = bw; s_lay(n->kid0 + k, x, c, w, ch); s_box_aw = 0; c += ch + sp; }
			else { s_lay(n->kid0 + k, c, y, cw, h); c += cw + sp; }
		}
		break; }
	case T_GRID: {
		int cols = n->cols > 0 ? n->cols : 1, i = 0; float sp = n->spacing == S_NONE ? 0 : sv(n->spacing, 0, 0), cw = 0, chh = 0;
		for (int k = 0; k < n->nkids; k++) { if (!s_cond(&snodes[n->kid0 + k])) continue; float a2, b2; s_measure(n->kid0 + k, w, h, &a2, &b2); if (a2 > cw) cw = a2; if (b2 > chh) chh = b2; }
		for (int k = 0; k < n->nkids; k++) {
			if (!s_cond(&snodes[n->kid0 + k])) continue;
			s_lay(n->kid0 + k, x + (i % cols) * (cw + sp), y + (i / cols) * (chh + sp), cw, chh); i++;
		}
		break; }
	case T_BAR: {
		const SExt *bx = sxs ? &sxs[ni] : &sx_none;
		if (!s_draw_on || (n->bval < 0 && bx->bvp < 0 && bx->vadj < 0)) break;
		float v, r, page;
		if (bx->vadj >= 0 && n->bval < 0 && bx->bvp < 0) {      /* adjustment <Adjustment object>: the viewport using it keeps value / range / page */
			int f, adj = eval_v(bx->vadj, &f); if (f != VT_OBJ || !h_ok(adj, VT_OBJ)) break;
			v = s_adj_get(adj, &s_sid_value, "value"); r = s_adj_get(adj, &s_sid_range, "range"); page = s_adj_get(adj, &s_sid_page, "page");
			if (v > r) v = r; if (v < 0) v = 0;      /* (float('inf') = the bottom) */
		} else if (bx->bvp >= 0) {              /* X/YScrollValue: the viewport's scroll position */
			int vp = s_vp_find(bx->bvp, 1); if (vp < 0) break;
			v = SV(vp); r = s_vp_range[vp]; page = s_vp_page[vp];
		} else {
			v = s_evf(n->bval); r = n->brange >= 0 ? s_evf(n->brange) : 1; page = r / 10;   /* Ren'Py: page defaults to range / 10 */
			if (n->bdelay >= 0) {
				float d = s_evf(n->bdelay), o = n->bold >= 0 ? s_evf(n->bold) : v, t = (float)(s_now - s_t0);
				if (d > 0 && t < d) v = o + (v - o) * t / d;
			}
		}
		if (v < 0) v = 0; if (v > r) v = r;
		int vert = bx->bflags & 1;
		if (((bx->bflags >> 1) & 1) ^ vert) v = r - v;          /* Ren'Py: bar_invert ^ bar_vertical */
		float fr = r > 0 ? v / r : 0;
		if (bx->bfore >= 0 || bx->baft >= 0) {    /* fore / aft pictures (left_bar / right_bar, top_bar / bottom_bar; Ren'Py Bar.render): */
			int thf = ent_file(focused && bx->bthumbh >= 0 ? bx->bthumbh : bx->bthumb);   /* the value splits the bar, the thumb sits between */
			float dim = vert ? h : w, cross = vert ? w : h, active = dim - bx->bfg - bx->bag, off = bx->bthoff > 0 ? bx->bthoff : 0, td = 0;
			if (s_file_ok(thf)) {
				if (bx->tbb || bx->tmin) { td = r > 0 && page > 0 ? active * page / (r + page) : active; if (td < bx->tmin) td = bx->tmin; }
				else td = vert ? files[thf].oh : files[thf].ow;
			} else off = 0;
			float avail = active - (td - 2 * off); if (avail < 0) avail = 0;
			float fs = (float)(int)(avail * fr + 0.5f), as = avail - fs; fs += bx->bfg; as += bx->bag;
			int osc[4]; memcpy(osc, s_scis, sizeof osc);
			for (int side = 0; side < 2; side++) {     /* bar_resizing: the picture drawn at its part's size; else full size, cropped to it */
				int f = side ? (focused && bx->bafth >= 0 ? bx->bafth : bx->baft) : (focused && bx->bforeh >= 0 ? bx->bforeh : bx->bfore);
				int bb = side ? bx->abb : bx->fbb; float sz = side ? as : fs, at = side ? dim - as : 0;
				if (f < 0) { f = bx->bbase; bb = bx->bbb; }        /* (a base_bar from a parent style for the other side) */
				if (f < 0 || sz <= 0) continue;
				SExt fe = sx_none; fe.bl = bb & 255; fe.bt = (bb >> 8) & 255; fe.br = (bb >> 16) & 255; fe.bb = (bb >> 24) & 255;
				if (bx->bflags & 4) { if (vert) s_draw_bg(f, x, y + at, w, sz, 0xFFFFFFFF, bb ? &fe : NULL); else s_draw_bg(f, x + at, y, sz, h, 0xFFFFFFFF, bb ? &fe : NULL); }
				else {
					if (vert) s_scissor(x, y + at, w, sz); else s_scissor(x + at, y, sz, h);
					s_draw_bg(f, x, y, w, h, 0xFFFFFFFF, bb ? &fe : NULL);
					memcpy(s_scis, osc, sizeof osc); if (s_scis[2]) sceGuScissor(s_scis[0], s_scis[1], s_scis[2], s_scis[3]); else sceGuScissor(0, 0, SCR_W, SCR_H);
				}
			}
			if (s_file_ok(thf)) {
				int framed = bx->tbb || bx->tmin; float tc = framed ? cross : vert ? files[thf].ow : files[thf].oh, pos = fs - off;
				SExt te = sx_none; te.bl = bx->tbb & 255; te.bt = (bx->tbb >> 8) & 255; te.br = (bx->tbb >> 16) & 255; te.bb = (bx->tbb >> 24) & 255;
				int th = focused && bx->bthumbh >= 0 ? bx->bthumbh : bx->bthumb;
				if (vert) s_draw_bg(th, framed ? x : x + (w - tc) / 2, y + pos, tc, td, 0xFFFFFFFF, bx->tbb ? &te : NULL);
				else s_draw_bg(th, x + pos, framed ? y : y + (h - tc) / 2, td, tc, 0xFFFFFFFF, bx->tbb ? &te : NULL);
			}
			break;
		}
		if (bx->bbase >= 0 || bx->bthumb >= 0) {       /* the game's bar pictures: base, thumb at the value (Ren'Py Bar.render) */
			if (bx->bbase >= 0) {
				SExt be = sx_none; be.bl = bx->bbb & 255; be.bt = (bx->bbb >> 8) & 255; be.br = (bx->bbb >> 16) & 255; be.bb = (bx->bbb >> 24) & 255;
				s_draw_bg(bx->bbase, x, y, w, h, 0xFFFFFFFF, bx->bbb ? &be : NULL);
			}
			int th = focused && bx->bthumbh >= 0 ? bx->bthumbh : bx->bthumb;
			int tf = ent_file(th);
			if (s_file_ok(tf)) {
				float dim = vert ? h : w, cross = vert ? w : h, active = dim - bx->bfg - bx->bag, off = bx->bthoff > 0 ? bx->bthoff : 0, td, tc;
				int framed = bx->tbb || bx->tmin;
				if (framed) { td = r > 0 && page > 0 ? active * page / (r + page) : active; if (td < bx->tmin) td = bx->tmin; tc = cross; }   /* a Frame thumb: page / (range + page) of the bar */
				else { td = vert ? files[tf].oh : files[tf].ow; tc = vert ? files[tf].ow : files[tf].oh; }
				float act2 = active - (td - 2 * off), pos = (r > 0 ? act2 * fr : act2) + bx->bfg - off;
				SExt te = sx_none; te.bl = bx->tbb & 255; te.bt = (bx->tbb >> 8) & 255; te.br = (bx->tbb >> 16) & 255; te.bb = (bx->tbb >> 24) & 255;
				if (vert) s_draw_bg(th, x, y + pos, tc, td, 0xFFFFFFFF, bx->tbb ? &te : NULL);
				else s_draw_bg(th, x + pos, framed ? y : y + (h - tc) / 2, td, tc, 0xFFFFFFFF, bx->tbb ? &te : NULL);
			}
			break;
		}
		fill_rect(x, y, w, h, 0x80202020);
		if (vert) fill_rect(x, y + h * (1 - fr), w, h * fr, n->color ? (unsigned)n->color | 0xFF000000 : 0xFFE0E0E0);
		else fill_rect(x, y, w * fr, h, n->color ? (unsigned)n->color | 0xFF000000 : 0xFFE0E0E0);
		break; }
	default: break;
	}
	if (focused && w * h < gw * gh * 0.5f) { s_frame(x - 2, y - 2, w + 4, h + 4, 0xC0000000, 1);   /* (not on a click-anywhere button) */
		 s_frame(x, y, w, h, 0xFF30D8FF, 2); }   /* amber ring, dark edge */
}

/* layout of every shown screen (bottom to top); a modal screen hides the focus of the ones below it */
/* a viewport bound to an Adjustment object (yadjustment): its raw value is the scroll position (clamped to
   0..range when drawn: float('inf') = the bottom), range / page are written back after each layout. Ren'Py's
   Viewport(replaces=old) on a changed viewport (its height here) copies the clamped value, which makes an
   `inf` finite: the chat stops following new messages after a menu changed the message area's height. */
static int s_sid_value = -2, s_sid_range = -2, s_sid_page = -2;
static float s_adj_get(int adj, int *sid, const char *nm) {
	if (*sid == -2) *sid = sx_find(nm);
	if (*sid < 0) return 0;
	int rf, v = get_attr(adj, VT_OBJ, *sid, &rf);
	return rf == VT_FLT ? vf(v, rf) : rf == VT_INT ? (float)v : 0;
}
static void s_adj_set(int adj, int *sid, const char *nm, float v) {
	if (*sid == -2) *sid = sx_find(nm);
	if (*sid < 0) return;
	if (v == (float)(int)v) set_attr(adj, VT_OBJ, *sid, (int)v, VT_INT); else set_attr(adj, VT_OBJ, *sid, fv(v), VT_FLT);
}
static void s_vp_adjust(int ni, int adj, float h, float mx) {
	if (!s_draw_on) {
		if (s_vp_ser[ni] == s_cur_serial && s_vp_lh[ni] != h) {      /* replaced: value = clamped old value */
			if (s_vp_drawn[ni]) {          /* (only when the old one was drawn: Viewport(replaces=) copies rendered ones) */
				float v = s_adj_get(adj, &s_sid_value, "value"), r = s_vp_lr[ni];
				if (v > r) v = r; if (v < 0) v = 0;
				s_adj_set(adj, &s_sid_value, "value", v);
			}
			s_vp_drawn[ni] = 0;
		}
		s_vp_ser[ni] = s_cur_serial; s_vp_lh[ni] = h;
	} else {       /* range / page come from the render (Ren'Py: Viewport.render), as the range a replacement copies */
		s_vp_lr[ni] = mx; s_vp_drawn[ni] = 1;
		if (s_adj_get(adj, &s_sid_range, "range") != mx) s_adj_set(adj, &s_sid_range, "range", mx);
		if (s_adj_get(adj, &s_sid_page, "page") != h) s_adj_set(adj, &s_sid_page, "page", h);
	}
	float v = s_adj_get(adj, &s_sid_value, "value");
	if (!(v < mx)) v = mx; if (!(v > 0)) v = 0;          /* (inf / nan clamp too) */
	SV(ni) = v;
}
static void s_vp_follow(int vp, float d) {      /* focus-follow / Scroll(): the bound adjustment gets the (finite) value */
	SV(vp) += d;
	if (sxs && sxs[vp].vadj >= 0) { int f, adj = eval_v(sxs[vp].vadj, &f); if (f == VT_OBJ && h_ok(adj, VT_OBJ)) s_adj_set(adj, &s_sid_value, "value", SV(vp) < 0 ? 0 : SV(vp)); }
}
static void s_measure_screen(int sid, float aw, float ah, float *w, float *h) {    /* E_MEASURE: a synthetic screen's content */
	*w = *h = 0;
	if (sid < 0 || sid >= nscr || sdefs[sid].root < 0) return;
	const SNode *r = &snodes[sdefs[sid].root];
	if (r->nkids < 1) return;
	int od = s_draw_on; s_draw_on = 0;
	s_mc_off++;
	s_run_sets(sdefs[sid].root);
	s_measure(r->kid0, aw, ah, w, h);
	s_mc_off--;
	s_draw_on = od;
}
/* the analog stick scrolls (Ren'Py's mouse wheel): the viewport holding the focused button, else the tallest one
   laid out this frame; about a page per second at full tilt, a finite value (reaching the bottom = range, so the
   game's `value < range` test says "not scrolled up" again, as in Ren'Py) */
static int s_foc_index(void);
static void s_set_focus(int i);
static int s_scrolled;                  /* a viewport scrolled this frame (the mouse wheel was used up) */
static void s_stick_scroll(void) {
	static unsigned t_last; unsigned t = now_ms(), dt = t_last && t - t_last < 100 ? t - t_last : 16; t_last = t;
	s_scrolled = 0;
	int d = pad_ly - 128; if (d > -48 && d < 48) return;
	int vp = -1, fi = s_foc_index();
	if (fi >= 0 && sfoc[fi].vp >= 0) {        /* the focused button's viewport (its outermost scrollable one) */
		vp = sfoc[fi].vp;
		if (s_vp_range[vp] <= 0 && sfoc[fi].grp >= 0 && s_vp_range[sfoc[fi].grp] > 0) vp = sfoc[fi].grp;
		if (s_vp_range[vp] <= 0) vp = -1;
	}
	if (vp < 0) {          /* (the one under the screen's centre first, as the mouse wheel would) */
		float best = 0, cx = m_on() ? m_x : gx + gw / 2.f, cy = m_on() ? m_y : gy + gh / 2.f;   /* (mouse: under the cursor) */
		for (int i = 0; i < nsnode; i++) if (sxs && sxs[i].vp && s_vp_seen[i] == s_pass_no && s_vp_range[i] > 0) {
			const float *b = &s_vp_box[i * 4]; float score = b[2] * b[3] + (cx >= b[0] && cx < b[0] + b[2] && cy >= b[1] && cy < b[1] + b[3] ? 1e9f : 0);
			if (score > best) { best = score; vp = i; }
		}
	}
	if (vp < 0) return;
	float v = SV(vp) + (float)d / 127.f * s_vp_page[vp] * (float)dt / 1000.f;
	if (v < 0) v = 0; if (v > s_vp_range[vp]) v = s_vp_range[vp];
	s_vp_follow(vp, v - SV(vp));
	s_follow = 0;                         /* the stick moves freely: the focus follows it, not the other way round */
	s_stick_vp = s_vcanon ? s_vcanon[vp] : vp; s_scrolled = 1;
}
static void scr_pass(int draw) {
	unsigned p0 = now_us(), e0 = fc.emit;
	if (!s_mc) s_mc = calloc(S_MC_N, sizeof *s_mc);
	s_mc_gen++; if (!s_mc_gen) { if (s_mc) memset(s_mc, 0, S_MC_N * sizeof *s_mc); if (s_vm) memset(s_vm, 0, S_VM_N * sizeof *s_vm); s_mc_gen = 1; }
	int mc_was = s_mc_on; s_mc_on = 1;
	s_draw_on = draw; s_now = now_ms(); s_key = s_key_next = s_nl = 0; s_pass_no++;
	if (!draw) { nsfoc = 0; s_fire = -1; scr_keys_block = 0; s_timer_pending = 0; }
	for (int i = 0; i < nsshown; i++) {
		SDef *d = &sdefs[sshown[i].scr];
		if (!draw && (d->flags & SF_MODAL)) nsfoc = 0;
		s_pass_first = nsfoc; s_vp_top = -1;
		s_t0 = sshown[i].t0; s_imap = -1; s_pass_scr = sshown[i].scr; s_cur_serial = sshown[i].serial;
		if (!draw) s_run_sets(d->root);
		s_lay(d->root, gx, gy, gw, gh);
	}
	if (!draw && s_stick_vp >= 0) {      /* the stick scrolled the focused button's viewport: focus the nearest button in view */
		int cur = s_foc_index();
		if (cur >= 0 && sfoc[cur].vp >= 0 && (s_vcanon ? s_vcanon[sfoc[cur].vp] : sfoc[cur].vp) == s_stick_vp) {
			SFoc *c = &sfoc[cur]; float cy = c->y + c->h / 2;
			if (cy < c->vy || cy > c->vy + c->vh) {
				int bi = -1; float best = 1e9f;
				for (int i = 0; i < nsfoc; i++) {
					SFoc *f = &sfoc[i]; float fy = f->y + f->h / 2;
					if (f->vp < 0 || (s_vcanon ? s_vcanon[f->vp] : f->vp) != s_stick_vp || fy < f->vy || fy > f->vy + f->vh) continue;
					float dd = fabsf(fy - cy) + 0.3f * fabsf(f->x - c->x);
					if (dd < best) { best = dd; bi = i; }
				}
				if (bi >= 0) s_set_focus(bi);
			}
		}
		s_stick_vp = -1;
	}
	if (!draw) {           /* the focused button inside a viewport: scroll it into view (next frame) */
		for (int i = 0; i < nsfoc; i++) {
			SFoc *f = &sfoc[i];
			if (f->node != scr_focus || f->key != scr_focus_key || f->vp < 0 || !s_follow) continue;
			if (f->y < f->vy) s_vp_follow(f->vp, -(f->vy - f->y + 8));
			else if (f->y + f->h > f->vy + f->vh) s_vp_follow(f->vp, f->y + f->h - (f->vy + f->vh) + 8);
		}
	}
	s_mc_on = mc_was; s_mc_gen++;
	if (draw) { fc.scr1 += now_us() - p0; } else { fc.scr0 += now_us() - p0; fc.emit = e0; }
}
/* Ren'Py: when an interaction starts the screens update first, then the new screens' `on "show"` actions run (and
   the screens update again). Done before the frame is drawn, so a viewport replaced by it copies the range of the
   last render (one that did not show what the script added since). */
static void s_run_onshow(void) {
	if (!s_nonshow) return;
	scr_pass(0);
	int q[8], nq = s_nonshow; memcpy(q, s_onshow_q, sizeof q); s_nonshow = 0;
	for (int i = 0; i < nq; i++) scr_run_actions_from_code(q[i]);
	scr_pass(0);
}
static void scr_draw(void) {
	if (!nsshown || (debug_flags & 2048)) return;
	s_run_onshow();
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
		if (a[0] == A_ACTV) { int o = eval(a[1]); if (o != off) n = s_flat(o, out, n, max); continue; }
		SRun *r = &out[n++]; memset(r, 0, sizeof *r);
		r->type = a[0]; r->a = a[1]; r->b = a[2]; r->c = a[3];
		if (a[0] == A_SHOWX || a[0] == A_HIDEX) r->val = eval_v(a[1], &r->isstr);
		if (a[0] == A_SETVAR || a[0] == A_JUMPX) r->val = eval_v(a[0] == A_SETVAR ? a[2] : a[1], &r->isstr);
		if (a[0] == A_TOGGLE && a[2] > 0) { r->val = eval_v(a[2] - 1, &r->isstr); int f2; r->pv[0] = eval_v(a[3] - 1, &f2); r->pv[1] = f2; }   /* ToggleVariable(v, true, false) */
		if (a[0] == A_RETURN || a[0] == A_SCROLL || a[0] == A_NOTICE) r->val = eval_v(a[1], &r->isstr);
		if (a[0] == A_SHOW && a[2] > 0 && a[2] < nsact) { int np = sact[a[2]]; if (np > 16) np = 16; scr_eval_pairs(&sact[a[2] + 1], np, r->pv); r->np = np; }
	}
	return n;
}
static int label_by_name(const char *nm) {
	for (int i = 0; i < nlabel; i++) if (!strcmp(str[label_name[i]], nm)) return label_pc[i];
	return -1;
}
static void scr_end_transient(void) {
	for (int i = nsshown - 1; i >= 0; i--) if (sshown[i].transient) scr_hide(sshown[i].scr);
}
static void s_leave_call(void) {      /* the interaction ends: called screens go away */
	for (int i = nsshown - 1; i >= 0; i--) {
		int hide = sshown[i].call;
		for (int k = 0; k < s_ncall_tag && !hide; k++) hide = scr_tag_eq(scr_tag_key(sshown[i].scr), s_call_tag[k]);
		if (hide) { scr_hide(sshown[i].scr); if (i > nsshown) i = nsshown; }
	}
	s_ncall_tag = 0;
	for (int i = 0; i < nsshown; i++) sshown[i].during = 0;
}
static void s_goto(int target) {
	if (target < 0) { lr_printf("warn", "screen action: unknown label"); return; }
	if (state == ST_TITLE) { int keep = start_pc; start_pc = target; begin_game(); start_pc = keep; return; }
	s_leave_call();
	pc = target; set_state(ST_RUN); run();
}
static SRun s_run[24]; static int s_nrun;
static void scr_gc_roots(void (*mark)(int, int)) {     /* pyobj.c: values of the actions being run */
	for (int i = 0; i < s_nfor; i++) mark(s_for_list[i], 2);
	if (s_vm) for (int i = 0; i < S_VM_N; i++) if (s_vm[i].gen == s_mc_gen && s_vm[i].kind == 2) mark(s_vm[i].v, s_vm[i].f);   /* memoized `for` lists of this pass */
	for (int i = 0; i < nsfoc; i++) for (int q = 0; q < sfoc[i].nl; q++) mark(sfoc[i].lval[q], sfoc[i].lf[q]);
	for (int i = 0; i < s_nrun && i < 24; i++) { mark(s_run[i].val, s_run[i].isstr); for (int k = 0; k < s_run[i].np; k++) mark(s_run[i].pv[k * 3 + 1], s_run[i].pv[k * 3 + 2]); }
}
/* renpy.run(...) from game code: actions that leave the code (Jump, Return, Call, menus ...) wait until the
 * function / screen action returns (scr_flush_deferred); the rest run at once */
static int s_defer[8], s_ndefer;
static void scr_run_actions(int off);
static void scr_run_actions_from_code(int off) {
	if (off <= 0 || off >= nsact) return;
	int leaves = 0, cnt = sact[off];
	for (int i = 0; i < cnt; i++) { int t = sact[off + 1 + i * 4]; leaves |= t == A_JUMP || t == A_JUMPX || t == A_CALL || t == A_RETURN || t == A_START || t == A_SHOWMENU || t == A_MAINMENU || t == A_QUIT || t == A_CODE || t == A_IF || t == A_ACTV; }
	if (leaves && (sub_depth || act_mode)) { if (s_ndefer < 8) s_defer[s_ndefer++] = off; return; }
	scr_run_actions(off);
}
static void scr_flush_deferred(void) {
	int q[8], nq = s_ndefer; memcpy(q, s_defer, sizeof q); s_ndefer = 0;
	for (int i = 0; i < nq; i++) scr_run_actions(q[i]);
}
static void scr_run_actions(int off) {
	SRun *r = s_run;
	gc_lock++; int n = s_flat(off, r, 0, 24); gc_lock--; s_nrun = n;
	for (int i = 0; i < n; i++) {
		SRun *a = &r[i];
		switch (a->type) {
		case A_SETVAR: if (a->a < nvar) {      /* (persistent.bin is rewritten only for a changed value: a repeating timer setting it again wrote the card every second) */
			if (is_pers && is_pers[a->a] && (vars[a->a] != a->val || var_str[a->a] != a->isstr)) pers_dirty = 1;
			vars[a->a] = a->val; var_str[a->a] = a->isstr; } break;
		case A_TOGGLE: if (a->a < nvar) {
			if (a->b > 0) { int on = v_eq(vars[a->a], var_str[a->a], a->val, a->isstr, 0); vars[a->a] = on ? a->pv[0] : a->val; var_str[a->a] = (unsigned char)(on ? a->pv[1] : a->isstr); }
			else { vars[a->a] = !vars[a->a]; var_str[a->a] = 0; }
			if (is_pers && is_pers[a->a]) pers_dirty = 1; } break;
		case A_SHOW: scr_show_transient = a->c == 1; scr_show(a->a, 0, a->pv, a->np); break;
		case A_HIDE: scr_hide(a->a < 0 ? s_cur_scr : a->a); break;
		case A_SHOWX: case A_HIDEX: {
			const char *nm = a->isstr == VT_STR ? S_(a->val) : "";
			for (int i = 0; i < nscr; i++) if (sdefs[i].root >= 0 && !strcmp(str[sdefs[i].name], nm)) { if (a->type == A_SHOWX) scr_show(i, 0, NULL, 0); else scr_hide(i); break; }
			break; }
		case A_TOGGLESCREEN: if (scr_find(a->a) >= 0) scr_hide(a->a); else scr_show(a->a, 0, NULL, 0); break;
		case A_PLAY:
			{ int f[16], k = aud_items(&a->b, 1, a->a, f, 16);
			if (a->a == 0) music_request(VN_PLAY, f, k, 0, 0, 1);
			else if (a->a != 2) clips_play(aud_slot(a->a), f, k, 0); }
			break;
		case A_STOP:
			if (a->a == 0) music_request(VN_STOP, NULL, 0, 0, 300, 0);
			else if (a->a != 2) clips_stop(aud_slot(a->a));
			break;
		case A_JUMP: if (lq_ok(&lq_ret, -2 - a->a)) lr_printf("screen", "jump %d", a->a); s_goto(a->a); return;
		case A_JUMPX: s_goto(a->isstr ? label_by_name(str[a->val < nstr ? a->val : nstr]) : -1); return;
		case A_CALL: {
			int back = state == ST_SCREEN ? scr_resume_pc : pc;
			if (a->a < 0) return;
			s_leave_call(); if (sp < 64) stack[sp++] = back;
			pc = a->a; set_state(ST_RUN); run(); return; }
		case A_RETURN: {
			int later = 0;     /* [Return(), Jump(x)]: Ren'Py runs the whole list and the jump wins */
			for (int j = i + 1; j < n; j++) later |= r[j].type == A_JUMP || r[j].type == A_JUMPX || r[j].type == A_CALL;
			if (later) { if (state == ST_SCREEN && scr_ret_var >= 0 && scr_ret_var < nvar) { vars[scr_ret_var] = a->val; var_str[scr_ret_var] = a->isstr; } break; }
		}
			if (state == ST_SAY || state == ST_PAUSE) {      /* a shown screen's Return() ends the say / pause it sits on (Ren'Py) */
				if (lq_ok(&lq_ret, -1)) lr_printf("screen", "return ends the interaction");
				set_state(ST_RUN); run(); return;
			}
			if (state != ST_SCREEN) break;
			if (scr_ret_var >= 0 && scr_ret_var < nvar) { vars[scr_ret_var] = a->val; var_str[scr_ret_var] = a->isstr; }
			if (lq_ok(&lq_ret, a->val)) lr_printf("screen", "return %d", a->val);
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
		case A_CODE: {                 /* Action subclass / Function(game_fn): runs until OP_ARET or a jump */
			if (a->a < 0 || a->a >= ncode) break;
			act_mode = 1; act_pc = pc; act_state = state;
			pc = a->a; state = ST_RUN; run();
			if (act_mode) { act_mode = 0; lr_printf("warn", "screen action code stopped at %d", pc); pc = act_pc; state = act_state; }
			if (s_ndefer) { scr_flush_deferred(); return; }
			if (state != act_state || pc != act_pc) return;      /* it jumped: the rest of the list is dropped */
			break; }
		case A_SCROLL: {               /* Scroll(id, "vertical increase/decrease", amount): a step = page / 10 (Ren'Py) */
			int vp = s_vp_find(a->val, a->isstr);
			if (vp >= 0 && (a->b == 1 || a->b == -1)) {
				float d = a->c ? s_vp_page[vp] : s_vp_page[vp] / 10; SV(vp) += a->b * d;
				if (SV(vp) < 0) SV(vp) = 0; if (SV(vp) > s_vp_range[vp]) SV(vp) = s_vp_range[vp];
				s_vp_follow(vp, 0);
			}
			break; }
		case A_NOTICE: if (a->isstr) notice(S_(a->val)); break;
		case A_CAPFOCUS: case A_CLRFOCUS: s_capture(a->a, a->type == A_CAPFOCUS); break;
		case A_MAINMENU:
			if (a->a && state != ST_TITLE && !scr_title_on) { open_sys(); list.sel = 5; return; }    /* confirm (Ren'Py's default): the system menu on "Main menu" */
			open_title(); return;
		case A_QUIT: exit_requested = 1; return;
		default: break;
		}
	}
}

/* ---- focus navigation */
/* 1: the action list ends a screen call (Return / Jump / Call), 2: it shows a screen holding such a button, 0 */
static int s_sys_action(int off) {       /* the list opens a game menu / the main menu / quits */
	if (off <= 0 || off >= nsact) return 0;
	for (int i = 0; i < sact[off]; i++) { int t = sact[off + 1 + i * 4]; if (t == A_SHOWMENU || t == A_MAINMENU || t == A_QUIT) return 1; }
	return 0;
}
static int s_node_exits(int n, int depth);
static int s_exit_prio(int off, int depth) {
	if (off <= 0 || off >= nsact) return 0;
	int cnt = sact[off], best = 0;
	for (int i = 0; i < cnt; i++) {
		const int *a = &sact[off + 1 + i * 4]; int p = 0;
		if (a[0] == A_RETURN || a[0] == A_JUMP || a[0] == A_JUMPX || a[0] == A_CALL) p = 1;
		else if (a[0] == A_ACTV && depth < 4) p = s_exit_prio(eval(a[1]), depth + 1);
		else if (a[0] == A_IF && depth < 4) { int p1 = s_exit_prio(a[2], depth + 1), p2 = s_exit_prio(a[3], depth + 1); p = p1 && (!p2 || p1 < p2) ? p1 : p2; }
		else if (a[0] == A_SHOW && depth > 0 && a[1] >= 0 && a[1] < nscr && s_node_exits(sdefs[a[1]].root, 0)) p = 2;
		if (p && (!best || p < best)) best = p;
	}
	return best;
}
static int s_node_exits(int n, int depth) {
	if (n < 0 || n >= nsnode || depth > 24) return 0;
	if (s_exit_prio(snodes[n].action, 0) == 1) return 1;
	for (int k = 0; k < snodes[n].nkids; k++) if (s_node_exits(snodes[n].kid0 + k, depth + 1)) return 1;
	return 0;
}
static int s_foc_index(void);
static int s_focus_rect(float *y, float *h) { int i = s_foc_index(); if (i < 0) return 0; *y = sfoc[i].y; *h = sfoc[i].h; return 1; }
static int s_foc_index(void) { for (int i = 0; i < nsfoc; i++) if (sfoc[i].node == scr_focus && sfoc[i].key == scr_focus_key) return i; return -1; }
static void s_set_focus(int i) { scr_focus = sfoc[i].node; scr_focus_key = sfoc[i].key; }
/* focus groups: screens with buttons in two or more separate viewports (a chat: channels | messages | members) get
 * one group per outermost viewport, plus one for the buttons outside any (top bar, quick menu, choices). L / R step
 * through the groups (viewport groups left to right by their centre, then the outside one); the d-pad stays inside
 * the focused group. Fewer than two viewport groups: no groups (L / R as before). */
#define S_NGRP 8
static int s_grp_id[S_NGRP], s_grp_n; static float s_grp_cx[S_NGRP];
static int s_grp_mem[S_NGRP], s_grp_memn[S_NGRP], s_grp_memk[S_NGRP], s_grp_nmem;     /* last focus per group */
static int s_groups(void) {
	float mn[S_NGRP], mx[S_NGRP]; int nvpg = 0; s_grp_n = 0;
	for (int i = 0; i < nsfoc; i++) {
		int g = sfoc[i].grp, k = 0;
		while (k < s_grp_n && s_grp_id[k] != g) k++;
		if (k == s_grp_n) { if (s_grp_n >= S_NGRP) continue; s_grp_id[k] = g; mn[k] = 1e9f; mx[k] = -1e9f; s_grp_n++; if (g >= 0) nvpg++; }
		if (sfoc[i].x < mn[k]) mn[k] = sfoc[i].x; if (sfoc[i].x + sfoc[i].w > mx[k]) mx[k] = sfoc[i].x + sfoc[i].w;
	}
	if (nvpg < 2) { s_grp_n = 0; return 0; }
	for (int k = 0; k < s_grp_n; k++) s_grp_cx[k] = s_grp_id[k] < 0 ? 1e9f : (mn[k] + mx[k]) / 2;    /* (the outside group last) */
	for (int a = 1; a < s_grp_n; a++) for (int b = a; b > 0 && s_grp_cx[b] < s_grp_cx[b - 1]; b--) {
		float t = s_grp_cx[b]; s_grp_cx[b] = s_grp_cx[b - 1]; s_grp_cx[b - 1] = t; int u = s_grp_id[b]; s_grp_id[b] = s_grp_id[b - 1]; s_grp_id[b - 1] = u;
	}
	return s_grp_n;
}
static int s_group_step(int dir) {
	if (s_groups() < 2) return 0;
	int cur = s_foc_index(), cg = cur >= 0 ? sfoc[cur].grp : -2, k = 0;
	while (k < s_grp_n && s_grp_id[k] != cg) k++;
	if (cur >= 0) {        /* remember where the focus was in the group it leaves */
		int m = 0; while (m < s_grp_nmem && s_grp_mem[m] != cg) m++;
		if (m == s_grp_nmem && s_grp_nmem < S_NGRP) s_grp_nmem++;
		if (m < S_NGRP) { s_grp_mem[m] = cg; s_grp_memn[m] = sfoc[cur].node; s_grp_memk[m] = sfoc[cur].key; }
	}
	int tg = s_grp_id[k == s_grp_n ? (dir > 0 ? 0 : s_grp_n - 1) : (k + dir + s_grp_n) % s_grp_n];
	for (int m = 0; m < s_grp_nmem; m++) if (s_grp_mem[m] == tg)
		for (int i = 0; i < nsfoc; i++) if (sfoc[i].grp == tg && sfoc[i].node == s_grp_memn[m] && sfoc[i].key == s_grp_memk[m]) {
			float fy = sfoc[i].y + sfoc[i].h / 2;
			if (sfoc[i].vp < 0 || (fy >= sfoc[i].vy && fy <= sfoc[i].vy + sfoc[i].vh)) { s_set_focus(i); s_follow = 1; return 1; }
		}
	float cy = cur >= 0 ? sfoc[cur].y + sfoc[cur].h / 2 : 0, best = 1e9f; int bi = -1;
	for (int i = 0; i < nsfoc; i++) {        /* else the button in view nearest the old focus' height */
		if (sfoc[i].grp != tg) continue;
		float fy = sfoc[i].y + sfoc[i].h / 2, d = fabsf(fy - cy);
		if (sfoc[i].vp >= 0 && (fy < sfoc[i].vy || fy > sfoc[i].vy + sfoc[i].vh)) d += 1e6f;
		if (d < best) { best = d; bi = i; }
	}
	if (bi >= 0) { s_set_focus(bi); s_follow = 1; }
	return 1;
}
static void s_move(int dx, int dy) {
	int cur = s_foc_index();
	if (cur < 0) { if (nsfoc) s_set_focus(0); return; }
	int grouped = s_groups() >= 2;
	for (int pass = grouped ? 0 : 1; pass < (grouped ? 1 : 2); pass++) {       /* grouped: only inside the focused group (L / R change groups) */
	float cx = sfoc[cur].x + sfoc[cur].w / 2, cy = sfoc[cur].y + sfoc[cur].h / 2, best = 1e9f; int bi = -1;
	for (int i = 0; i < nsfoc; i++) {
		if (i == cur || (!pass && sfoc[i].grp != sfoc[cur].grp)) continue;
		float ox = sfoc[i].x + sfoc[i].w / 2 - cx, oy = sfoc[i].y + sfoc[i].h / 2 - cy;
		float along = dx ? ox * dx : oy * dy, across = dx ? oy : ox;
		if (along <= 1) continue;
		/* across: the gap between the two boxes' extents across the move (0 when they overlap, like Ren'Py's
		 * focus_nearest), so a left-aligned column of buttons of different widths is walked in order; the
		 * centre offset only breaks ties */
		float a0 = dx ? sfoc[cur].y : sfoc[cur].x, a1 = a0 + (dx ? sfoc[cur].h : sfoc[cur].w);
		float b0 = dx ? sfoc[i].y : sfoc[i].x, b1 = b0 + (dx ? sfoc[i].h : sfoc[i].w);
		float gap = b0 > a1 ? b0 - a1 : a0 > b1 ? a0 - b1 : 0;
		float d = along + 2.5f * gap + 0.25f * (across < 0 ? -across : across);
		if (d < best) { best = d; bi = i; }
	}
	if (bi >= 0) { s_set_focus(bi); s_follow = 1; return; }
	}
}

/* per frame, before the state machine: timers, swallowed keys, focus input for called screens / the game's
 * main menu. Returns 1 when it handled the frame. */
static int s_click_anywhere(int i) { return sfoc[i].w * sfoc[i].h >= SCR_W * SCR_H * 0.85f; }
/* mouse mode: the topmost button under the cursor (later entries are drawn above; a viewport clips its buttons) */
static int s_mouse_hit(void) {
	for (int i = nsfoc - 1; i >= 0; i--) {
		const SFoc *f = &sfoc[i];
		float fw = f->w, fh = f->h;
		if (snodes[f->node].type == T_INPUT) { if (fw < 48) fw = 48; if (fh < 16) fh = 16; }   /* (an empty field: a caret wide) */
		if (m_x < f->x || m_x >= f->x + fw || m_y < f->y || m_y >= f->y + fh) continue;
		if (f->vp >= 0 && (m_y < f->vy || m_y >= f->vy + f->vh)) continue;
		return i;
	}
	return -1;
}
static int s_in_ret = -1, s_in_ret_key;     /* the focus that opened the keyboard: given back when it closes (d-pad path) */
/* a button whose action toggled an input on (InputValue.Toggle, often with a ToggleScreenVariable showing the
 * field): Circle-cancel runs it again, as clicking it again in Ren'Py ends editing, so the screen's own state goes
 * back too (else the next click toggles the focus on while hiding the field: a keyboard that never reopens) */
static int s_in_btn = -1, s_in_btn_scr, s_in_btn_obj;
static void scr_input_cancelled(int obj) {
	int nd = s_in_btn; s_in_btn = -1;
	if (nd < 0 || obj != s_in_btn_obj || scr_find(s_in_btn_scr) < 0 || snodes[nd].action <= 0) return;
	in_focus = obj; in_focus_f = VT_OBJ;              /* (the toggle turns it off) */
	s_cur_scr = s_in_btn_scr; scr_run_actions(snodes[nd].action);
	if (in_focus == obj) in_focus = in_focus_f = 0;
}
static int m_target(void) {           /* mouse: the cursor is over a list row or a button (not a click-anywhere one) */
	if (state == ST_INPUT) return kb_hit() >= 0;
	if (mhit_list() >= 0) return 1;
	int i = s_mouse_hit(); return i >= 0 && !s_click_anywhere(i);
}
/* mouse mode, cursor hidden: where it waits (the centre of the d-pad's focus: keyboard key, list row, screen button) */
static int m_focus_pos(float *x, float *y) {
	float fx = -1, fy = -1;
	if (state == ST_INPUT) {
		int bc = in_col < 4 ? 0 : in_col < 8 ? 4 : 8;      /* (the last row: Space / Del / Enter) */
		for (int k = 0; k < nkbhit; k++) if (kbhit[k].r == in_row && kbhit[k].c == (in_row < KB_ROWS ? in_col : bc)) { fx = kbhit[k].x + kbhit[k].w / 2.f; fy = kbhit[k].y + kbhit[k].h / 2.f; break; }
	} else if ((state == ST_MENU || state == ST_TITLE || state == ST_SYS || state == ST_SLOTS || state == ST_PREFS) && list.n)
		for (int k = 0; k < nmh && mh_gen == list_gen; k++) if (mh[k].i == list.sel) { fx = mh[k].x + mh[k].w / 2.f; fy = mh[k].y + mh[k].h / 2.f; }
	if (fx < 0 && state != ST_INPUT && s_dpad_nav) {      /* (the game's own main menu: a screen over ST_TITLE) */
		int i = s_foc_index();
		if (i >= 0 && !s_click_anywhere(i)) { fx = sfoc[i].x + sfoc[i].w / 2; fy = sfoc[i].y + sfoc[i].h / 2; }
	}
	if (fx < 0 || fy < 0) return 0;
	if (fx > SCR_W - 1) fx = SCR_W - 1; if (fy > SCR_H - 1) fy = SCR_H - 1;
	*x = fx; *y = fy; return 1;
}
static int scr_input(void) {
	s_dpad_nav = 0;                     /* (set below where the screens take the d-pad) */
	if (state == ST_SCREEN) {           /* the called screen went away (hidden by an action): continue the script,
		 * unless an action showed another screen meanwhile (Ren'Py keeps waiting for a Return from it:
		 * [Hide(), Show("next")]) */
		int any = 0; for (int i = 0; i < nsshown; i++) any |= sshown[i].call | sshown[i].during;
		if (!any) { s_ncall_tag = 0; pc = scr_resume_pc; set_state(ST_RUN); run(); return 1; }
	}
	if (!nsshown) return 0;
	int in_game = state == ST_SAY || state == ST_PAUSE || state == ST_TRANS || state == ST_RUN || state == ST_MENU || state == ST_SCREEN;
	int titled = state == ST_TITLE && scr_title_on;
	if (!in_game && !titled) return 0;
	s_in_open = -1;
	scr_pass(0);
	s_run_onshow();
	if (s_in_open >= 0) {
		SNode *n = &snodes[s_in_open]; int obj; const char *t = s_input_text(n, &obj);
		for (int i = 0; i < nsfoc; i++) if (sfoc[i].node == s_in_open) { s_set_focus(i); s_cur_scr = sfoc[i].scr; }
		if (obj) { s_in_ret = scr_focus; s_in_ret_key = scr_focus_key; in_focus = obj; in_focus_f = VT_OBJ; input_begin_screen(obj, t, n->key, n->idle, n->hover); return 1; }
	}
	if (s_fire > 0) {
		/* Ren'Py runs a timer's action and keeps handling input in the same interaction. Returning here every time
		 * one fired swallowed the pad: a `timer 0.1 repeat True` (one game's block_progression, waiting for the
		 * player to open a channel) fires on every frame once frames take >= 100 ms on the PSP, so no press was ever
		 * seen. Only when the action changed the interaction (a Return / Jump, a screen shown or hidden, a code
		 * action still running) does the frame end here; otherwise the pad is read below as usual. */
		int st0 = state, ns0 = nsshown, ser0 = s_serial, pc0 = pc, rp0 = scr_resume_pc;
		if (lq_ok(&lq_timer, s_fire_node)) lr_printf("screen", "timer fired (%d ms%s)", s_fire_ms, s_fire_rep ? ", repeating" : "");
		s_cur_scr = s_fire_scr;      /* Hide() in a timer hides the timer's own screen (not the last clicked one) */
		scr_run_actions(s_fire);
		if (state != st0 || nsshown != ns0 || s_serial != ser0 || pc != pc0 || scr_resume_pc != rp0 || act_mode) return 1;
	}
	s_stick_scroll();
	/* mouse mode: the button under the cursor is the focus (hover), none when over nothing; Cross clicks it, also
	 * where the d-pad doesn't reach (a quick menu during dialogue); held on a horizontal bar it sets the value there */
	if (s_in_ret >= 0 && state != ST_INPUT && nsfoc) {
		for (int i = 0; i < nsfoc; i++) if (sfoc[i].node == s_in_ret && sfoc[i].key == s_in_ret_key) { s_set_focus(i); break; }
		s_in_ret = -1;
	}
	int m_click = 0, m_hit = -1;
	if (m_on() && state != ST_TRANS) {
		/* a bar grabbed by a Cross press keeps the drag (and the focus) until Cross is let go, wherever the cursor
		 * goes (Ren'Py grabs it): the value follows the cursor, clamped to the bar's ends */
		static int grab_node = -1, grab_scr = -1, grab_key; int gi = -1;
		if (!(pad_now & PSP_CTRL_CROSS)) grab_node = -1;
		for (int i = 0; grab_node >= 0 && i < nsfoc; i++) if (sfoc[i].node == grab_node && sfoc[i].scr == grab_scr && sfoc[i].key == grab_key) { gi = i; break; }
		if (gi < 0) grab_node = -1;
		m_hit = gi >= 0 ? gi : s_mouse_hit();
		if (m_hit >= 0) s_set_focus(m_hit); else scr_focus = -1;
		SFoc *fo = m_hit >= 0 ? &sfoc[m_hit] : NULL;
		if (fo && snodes[fo->node].type == T_BAR && (pad_now & PSP_CTRL_CROSS) && (gi >= 0 || pressed(PSP_CTRL_CROSS))) {
			grab_node = fo->node; grab_scr = fo->scr; grab_key = fo->key;
			SNode *bn = &snodes[fo->node]; const SExt *bx = &sxs[fo->node];
			for (int q = 0; q < fo->nl; q++) if (fo->lv[q] >= 0 && fo->lv[q] < nvar) { vars[fo->lv[q]] = fo->lval[q]; var_str[fo->lv[q]] = (unsigned char)fo->lf[q]; }
			int v = eval(bn->bval), r = bn->brange >= 0 ? eval(bn->brange) : 1;
			float at = fo->w >= fo->h ? (m_x - fo->x) / (fo->w > 1 ? fo->w : 1) : (m_y - fo->y) / (fo->h > 1 ? fo->h : 1);   /* (vbar: top = 0) */
			int nv = (int)(at * r + 0.5f); if (nv < 0) nv = 0; if (nv > r) nv = r;
			if (nv != v && bx->bvar >= 0 && bx->bvar < nvar) { vars[bx->bvar] = nv; var_str[bx->bvar] = 0; s_cur_scr = fo->scr; scr_run_actions(bn->action); }
			return 1;
		}
		m_click = fo && pressed(PSP_CTRL_CROSS);
	}
	/* `key` statements: run their action (focus keys only when nothing is focusable) */
	unsigned null_keys = 0;              /* buttons the shown screens swallow (pressed or not) */
	if (m_click) m_eat |= PSP_CTRL_CROSS;     /* (a click on a button is not a `key` press) */
	for (int i = nsshown - 1; i >= 0; i--) {
		SDef *d = &sdefs[sshown[i].scr];
		int stack_[64], top = 0; stack_[top++] = d->root;
		while (top) {
			int ni = stack_[--top]; SNode *n = &snodes[ni];
			if (!s_cond(n)) continue;
			if (n->type == T_KEY && (n->action <= 0 || (sact[n->action] == 1 && sact[n->action + 1] == A_NULL))) null_keys |= n->key;
			if (n->type == T_KEY && (n->key & pad_now)) {
				int dpad = n->key & 0xF0;
				if (dpad && nsfoc) continue;
				int null_only = n->action <= 0 || (sact[n->action] == 1 && sact[n->action + 1] == A_NULL);
				if (null_only) { scr_keys_block |= n->key; continue; }
				if (pressed(n->key)) { s_cur_scr = sshown[i].scr; scr_run_actions(n->action); return 1; }
			}
			if (n->type == T_FOR) continue;        /* (rows need their loop values: no keys looked for in them) */
			for (int k = 0; k < n->nkids && top < 64; k++) stack_[top++] = n->kid0 + k;
		}
	}
	/* shown (not called) screens take the buttons during say / pause when the game blocks advancing with
	 * `key ... action NullAction()` (a minigame: its buttons are the way on) or when they are modal */
	int modal = 0; for (int i = 0; i < nsshown; i++) if (sdefs[sshown[i].scr].flags & SF_MODAL) modal = 1;
	int blocked = (null_keys & PSP_CTRL_CROSS) || modal;
	static unsigned block_t0; static int guard_on;
	if (!blocked || nsfoc || s_timer_pending) { block_t0 = 0; guard_on = 0; }
	else if (!block_t0) block_t0 = now_ms() | 1;
	else if (state != ST_SCREEN && now_ms() - block_t0 > 8000) {     /* softlock guard: nothing to press, no timer */
		if (!guard_on) lr_printf("warn", "softlock guard: input blocked by a screen with no usable buttons, Cross let through");
		guard_on = 1; scr_keys_block &= ~PSP_CTRL_CROSS; blocked = 0;
	}
	m_eat &= ~PSP_CTRL_CROSS;
	int cross = pressed(PSP_CTRL_CROSS);       /* (before the blocked keys are masked: Cross presses the focused button) */
	if (scr_keys_block) pad_now &= ~scr_keys_block;
	/* not during a transition (`call screen x with dissolve`): it ends by time or Cross like any other (a modal screen
	 * shown under it took every press, so the transition never ended and the first presses hit the screen too early) */
	int take = state != ST_TRANS && (state == ST_SCREEN || titled || (blocked && nsfoc));
	s_dpad_nav = take && nsfoc;
	if (!take && !m_click) return 0;
	if (m_on() && cross && !m_click) return 1;      /* mouse: a click on no button */
	if (!(state == ST_SCREEN || titled) && (pad_now & ~pad_prev & 0xF0) && lq_ok(&lq_act, -1)) lr_printf("screen", "focus input (blocking screen, %d buttons)", nsfoc);
	if (pressed(PSP_CTRL_START)) { if (titled) open_prefs(ST_TITLE); else open_sys(); return 1; }   /* (the game's main menu: the player's Preferences, Mouse toggle) */
	if (s_foc_index() < 0 && nsfoc && s_prev_focus >= 0 && !m_on()) {     /* the screens shown since have no buttons: the old focus back */
		int ts = sfoc[nsfoc - 1].scr, ser = 0;
		for (int i = 0; i < nsshown; i++) if (sshown[i].scr == ts) ser = sshown[i].serial;
		if (ser < s_prev_serial) for (int i = 0; i < nsfoc; i++) if (sfoc[i].node == s_prev_focus && sfoc[i].key == s_prev_key) { s_set_focus(i); break; }
		s_prev_focus = -1;
	}
	if (s_foc_index() < 0 && nsfoc && !m_on()) {          /* first focus: the topmost screen's first button (a popup over a menu) */
		int top = nsfoc - 1; while (top > 0 && sfoc[top - 1].scr == sfoc[nsfoc - 1].scr) top--;
		int called_btn = 0;
		for (int i = 0; i < nsfoc && !called_btn; i++) for (int j = 0; j < nsshown; j++) if (sshown[j].scr == sfoc[i].scr && sshown[j].call) { called_btn = 1; break; }
		if (state == ST_SCREEN && !called_btn) {
			/* the called screen has no buttons (a wait for something done on the screens under it, one game's
			 * block_progression): start in their content (the first viewport's buttons: a channel list), not in a
			 * top bar */
			for (int i = top; i < nsfoc; i++) if (sfoc[i].grp >= 0) { top = i; break; }
		} else if (state == ST_SCREEN && s_sys_action(snodes[sfoc[top].node].action) &&
		           ({ int ch = -1; for (int i = top; i < nsfoc; i++) if (sfoc[i].scr == sfoc[top].scr && sfoc[i].key) { ch = i; break; } if (ch >= 0) top = ch; ch < 0; })) {
			/* (a called screen's repeated buttons - its menu items - came first above) */
			/* a called screen whose first button is a system one (a top bar's save / load / settings): rather the first
			 * button that ends the call, or opens a screen that can */
			int best = 3, bi = -1;
			for (int i = nsfoc - 1; i >= 0; i--) { int p = s_exit_prio(snodes[sfoc[i].node].action, 1); if (p && p <= best) { best = p; bi = i; } }
			if (bi >= 0) top = bi;
			else for (int i = top; i < nsfoc; i++) if (!s_sys_action(snodes[sfoc[i].node].action)) { top = i; break; }   /* else its first other button (not the close / save button) */
		}
		if (s_click_anywhere(top)) for (int i = top + 1; i < nsfoc; i++) if (sfoc[i].scr == sfoc[top].scr && !s_click_anywhere(i)) { top = i; break; }   /* (not a popup's close-anywhere button) */
		s_set_focus(top);
	}
	if (pressed(PSP_CTRL_CIRCLE)) {      /* Circle: the topmost screen's click-anywhere button (popups close with it) */
		int ts = sfoc[nsfoc - 1].scr;
		for (int i = 0; i < nsfoc; i++) if (sfoc[i].scr == ts && s_click_anywhere(i) && snodes[sfoc[i].node].action > 0) {
			if (lq_ok(&lq_act, -1)) lr_printf("screen", "circle: click-anywhere button node %d", sfoc[i].node);
			scr_run_actions(snodes[sfoc[i].node].action); return 1;
		}
	}
	if (pressed(PSP_CTRL_UP)) s_move(0, -1);
	if (pressed(PSP_CTRL_DOWN)) s_move(0, 1);
	int fi_ = s_foc_index();
	if (fi_ >= 0 && snodes[sfoc[fi_].node].type == T_BAR) {     /* a focused movable bar: Left / Right change its value (held: repeats) */
		static unsigned rep_t0, rep_last; unsigned tnow = now_ms();
		int dir = (pad_now & PSP_CTRL_RIGHT) ? 1 : (pad_now & PSP_CTRL_LEFT) ? -1 : 0, go = 0;
		if (pressed(PSP_CTRL_LEFT) || pressed(PSP_CTRL_RIGHT)) { go = 1; rep_t0 = rep_last = tnow; }
		else if (dir && tnow - rep_t0 > 400 && tnow - rep_last >= 30) { go = 1; rep_last = tnow; }
		if (go && dir) {
			SNode *bn = &snodes[sfoc[fi_].node]; const SExt *bx = &sxs[sfoc[fi_].node]; SFoc *fo = &sfoc[fi_];
			for (int q = 0; q < fo->nl; q++) if (fo->lv[q] >= 0 && fo->lv[q] < nvar) { vars[fo->lv[q]] = fo->lval[q]; var_str[fo->lv[q]] = (unsigned char)fo->lf[q]; }
			int v = eval(bn->bval), r = bn->brange >= 0 ? eval(bn->brange) : 1, nv = v + dir * (bx->bstep > 0 ? bx->bstep : 1);
			if (nv < 0) nv = 0; if (nv > r) nv = r;
			if (nv != v && bx->bvar >= 0 && bx->bvar < nvar) { vars[bx->bvar] = nv; var_str[bx->bvar] = 0; s_cur_scr = fo->scr; scr_run_actions(bn->action); return 1; }
		}
	} else {
		if (pressed(PSP_CTRL_LEFT)) s_move(-1, 0);
		if (pressed(PSP_CTRL_RIGHT)) s_move(1, 0);
	}
	int lr = pressed(PSP_CTRL_RTRIGGER) ? 1 : pressed(PSP_CTRL_LTRIGGER) ? -1 : 0;
	if (nsfoc && lr && !s_group_step(lr)) {
		int i = s_foc_index(); i = (i + (lr > 0 ? 1 : nsfoc - 1)) % nsfoc; s_set_focus(i);
	}
	unsigned el = now_ms() - state_since;
	int act = cross;
	if (autoplay_ms && el >= (unsigned)(titled ? 1500 : autoplay_ms) && nsfoc) {   /* autoplay: cycle through the choices */
		if (titled) { begin_game(); return 1; }
		s_set_focus(scr_auto_n++ % nsfoc); act = 1;
	}
	if (act && s_foc_index() >= 0) {
		SNode *n = &snodes[scr_focus]; SFoc *fo = &sfoc[s_foc_index()];
		for (int q = 0; q < fo->nl; q++) if (fo->lv[q] >= 0 && fo->lv[q] < nvar) { vars[fo->lv[q]] = fo->lval[q]; var_str[fo->lv[q]] = (unsigned char)fo->lf[q]; }   /* the button's `for` element */
		if (lq_ok(&lq_act, scr_focus)) lr_printf("screen", "activate node %d", scr_focus);
		state_since = now_ms(); s_cur_scr = fo->scr;
		if (n->type == T_BAR) return 1;            /* (Cross on a bar: nothing; Left / Right move it) */
		if (n->type == T_INPUT) { int obj; const char *t = s_input_text(n, &obj); if (obj) { s_in_ret = scr_focus; s_in_ret_key = scr_focus_key; in_focus = obj; in_focus_f = VT_OBJ; input_begin_screen(obj, t, n->key, n->idle, n->hover); } return 1; }
		int f0 = in_focus, fnode = scr_focus; in_focus_how = -1;
		s_act_show = 1; scr_run_actions(n->action); s_act_show = 0;
		if (in_focus_how == 2 && in_focus && in_focus != f0) { s_in_btn = fnode; s_in_btn_scr = fo->scr; s_in_btn_obj = in_focus; }
	}
	return 1;
}
#ifdef VN_HOST
/* host script `focus [N]`: the focus list (index, screen, node, rect, group; * = focused) */
void vnhost_focus(const char *arg) {
	if (arg && *arg) { int i = atoi(arg); if (i >= 0 && i < nsfoc) s_set_focus(i); return; }   /* focus N: move the focus there */
	int cur = s_foc_index();
	for (int i = 0; i < nsshown; i++) fprintf(stderr, "vnhost: shown %s\n", str[sdefs[sshown[i].scr].name]);
	for (int i = 0; i < nsfoc; i++) { SFoc *f = &sfoc[i];
		fprintf(stderr, "vnhost: foc %c%d scr=%d node=%d key=%d rect=%.0f,%.0f %.0fx%.0f grp=%d\n", i == cur ? '*' : ' ', i, f->scr, f->node, f->key, f->x, f->y, f->w, f->h, f->grp); }
}
#endif
