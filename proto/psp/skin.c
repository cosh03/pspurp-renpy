/* skin.c — the game's own Ren'Py template look (GUI1 section from convert.py gui_skin): textbox, namebox, choice
 * buttons, menu backgrounds, fonts, colours. #included by vn.c after the drawing helpers. MIT.
 * Absent keys keep the built-in look. Button-only input stays: the focused item gets the game's hover image/colour
 * plus a thin focus ring. */

static int gui(const char *k, int d) { for (int i = 0; i < ngui; i++) if (!strcmp(str[gui_key[i]], k)) return gui_val[i]; return d; }
typedef struct {
	int layout, textbox, namebox, ch_idle, ch_hover, frame, ov_main, ov_game, gm_bg;
	int choice_x, choice_w, choice_bd, tb_h, tb_ya, name_x, name_y, name_xa, nb[4], nb_w, dlg_x, dlg_y, dlg_w, dlg_xa, ch_w, ch_sp, chb[4], ch_xa, nav_x, tb_ph, tb_pya, tb_px, dlg_ya;
	unsigned text_col, ch_idle_col, ch_hover_col, idle_col, hover_col, accent;
} Skin;
static Skin skin;
#define LH(f) (fonts[f].lineh)
static void skin_init(void) {
	int nf = 0; while (nf < MAXFONT && fonts[nf].n) nf++;
	FD = gui("font_dialogue", 0); FN = gui("font_name", nf > 1 ? 1 : 0); FU = gui("font_ui", 0); FC = gui("font_choice", 0);
	if (FD >= nf) FD = 0; if (FN >= nf) FN = 0; if (FU >= nf) FU = 0; if (FC >= nf) FC = 0;
	FD0 = FD; FC0 = FC; apply_text_size();
	Skin *k = &skin;
	k->textbox = gui("textbox", -1); k->namebox = gui("namebox", -1); k->ch_idle = gui("choice_idle", -1); k->ch_hover = gui("choice_hover", -1);
	k->frame = gui("frame", -1); k->ov_main = gui("overlay_main", -1); k->ov_game = gui("overlay_game", -1); k->gm_bg = gui("game_menu_bg", -1);
	k->tb_h = gui("textbox_height", 0); k->layout = k->textbox >= 0 || gui("textbox_none", 0); k->tb_ya = gui("textbox_yalign", 1000);
	k->tb_ph = gui("textbox_pic_h", 0); k->tb_pya = gui("textbox_pic_yalign", 0);      /* a picture with its own height in the window (0: fills it) */
	k->dlg_ya = gui("dialogue_yalign", 0);                                                        /* > 0: the page of text aligned in the window, not from dlg_y down */
	k->tb_px = gui("textbox_pic_x", -99999);                                                      /* its left edge (-99999: centred) */
	k->name_x = gui("name_xpos", 16); k->name_y = gui("name_ypos", -LH(FN)); k->name_xa = gui("name_xalign", 0);
	const char *sides[4] = { "l", "t", "r", "b" }; char key[48];
	for (int i = 0; i < 4; i++) { snprintf(key, sizeof key, "namebox_borders_%s", sides[i]); k->nb[i] = gui(key, 4); }
	for (int i = 0; i < 4; i++) { snprintf(key, sizeof key, "choice_button_borders_%s", sides[i]); k->chb[i] = gui(key, 6); }
	k->nb_w = gui("namebox_width", 0);
	k->dlg_x = gui("dialogue_xpos", 16); k->dlg_y = gui("dialogue_ypos", 6); k->dlg_w = gui("dialogue_width", SCR_W - 32); k->dlg_xa = gui("dialogue_text_xalign", 0);
	k->ch_w = gui("choice_button_width", 0); k->ch_sp = gui("choice_spacing", 3); k->ch_xa = gui("choice_button_text_xalign", 0);
	k->nav_x = gui("navigation_xpos", 40); k->choice_x = gui("choice_x", -1); k->choice_w = gui("choice_w", 0); k->choice_bd = gui("choice_backdrop", -1);
	k->text_col = (unsigned)gui("text_color", (int)0xFFFFFFFF); k->idle_col = (unsigned)gui("idle_color", (int)0xFFD0D0D0);
	k->hover_col = (unsigned)gui("hover_color", (int)0xFFFFFFFF); k->accent = (unsigned)gui("accent_color", (int)0xFFB07838);
	k->ch_idle_col = (unsigned)gui("choice_button_text_idle_color", (int)k->idle_col); k->ch_hover_col = (unsigned)gui("choice_button_text_hover_color", (int)k->hover_col);
	/* the dialogue column: the game's width, but never narrower than 3/4 of the screen (our font is relatively bigger) */
	if (k->layout) {
		/* a textbox picture narrower than the screen (drawn at its own width) bounds the column */
		int L = 8, R = gw - 8;
		if (k->textbox >= 0 && k->textbox < nfile) {     /* its visible (cropped) part */
			FileRec *t = &files[k->textbox]; int ok = t->w > 0 && t->w <= t->ow, vw = ok ? t->w : t->ow, vx = ok ? t->ox : 0;
			if (vw < gw - 16) { L = (k->tb_px == -99999 ? (gw - t->ow) / 2 : k->tb_px) + vx + 6; R = L + vw - 12; if (L < 8) L = 8; if (R > gw - 8) R = gw - 8; }
		}
		int want = SCR_W * 3 / 4; if (want > R - L) want = R - L;
		if (k->dlg_w < want && k->dlg_xa >= 300) { int grow = want - k->dlg_w; k->dlg_w = want; k->dlg_x -= grow / 2; }   /* centred text: both sides */
		else if (k->dlg_w < want) {   /* left-aligned: grow to the right first (the game's margin stays), move left only if needed */
			int x = k->dlg_x < L ? L : k->dlg_x;
			k->dlg_x = x; k->dlg_w = want < R - x ? want : R - x;
			if (k->dlg_w < want * 4 / 5) { k->dlg_x = R - want < L ? L : R - want; k->dlg_w = R - k->dlg_x; }
		}
		if (k->dlg_x < L) k->dlg_x = L;
		if (k->dlg_x + k->dlg_w > R) k->dlg_w = R - k->dlg_x;
		say_wrap_w = k->dlg_w;
		int lines = (k->tb_h - k->dlg_y - 2) / LH(FD); box_page_lines = lines < 3 ? 3 : lines > 5 ? 5 : lines;
		box_lines = box_page_lines;
	}
}
/* part (sx0, sy0)-(sx1, sy1) of a single-tile texture into a rectangle (9-slice frames, stretched images) */
static void blit_sub(Tex *tx, float sx0, float sy0, float sx1, float sy1, float x, float y, float w, float h, unsigned color) {
	if (!tx || tx->ntiles < 1 || sx1 <= sx0 || sy1 <= sy0 || w <= 0 || h <= 0) return;
	Tile *t = &tx->tl[0]; int fmt = tx->fmt ? GU_PSM_4444 : GU_PSM_5650, pw = p2(t->w) > 512 ? 512 : p2(t->w);
	sceGuTexMode(fmt, 0, 0, 0); sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA); sceGuTexFilter(GU_LINEAR, GU_LINEAR); sceGuTexWrap(GU_CLAMP, GU_CLAMP);
	float ky = h / (sy1 - sy0);
	for (int row = (int)sy0; row < sy1;) {
		int bh = 1; while (bh * 2 <= t->h - row && bh * 2 <= 512) bh *= 2;
		if (row + bh < sy0) { row += bh; continue; }
		float a = sy0 > row ? sy0 : row, b = sy1 < row + bh ? sy1 : row + bh;
		sceGuTexImage(0, pw, bh, t->stride, (char *)t->px + row * t->stride * 2);
		sceGuTexFlush();
		TV *v = gu_mem(2 * sizeof(TV));
		v[0].u = sx0; v[0].v = a - row; v[1].u = sx1; v[1].v = b - row;
		v[0].x = x; v[1].x = x + w; v[0].y = y + (a - sy0) * ky; v[1].y = y + (b - sy0) * ky;
		v[0].c = v[1].c = color; v[0].z = v[1].z = 0;
		gu_draw(GU_SPRITES, TVT, 2, 0, v);
		row += bh;
	}
}
/* Frame(image, borders): corners kept, edges and centre stretched */
static void draw_frame(int f, float x, float y, float w, float h, const int *bd, unsigned color) {
	if (f < 0 || f >= nfile) return;
	Tex *tx = get_tex(f); if (!tx) return;
	if (tx->ntiles != 1) { draw_tex2(tx, x, y, w / tx->w, h / tx->h, color); return; }
	float l = bd[0], t = bd[1], r = bd[2], b = bd[3], W = tx->w, H = tx->h;
	if (l + r > w) { float k = w / (l + r); l *= k; r *= k; }
	if (t + b > h) { float k = h / (t + b); t *= k; b *= k; }
	if (l + r >= W) l = r = 0; if (t + b >= H) t = b = 0;
	float xs[4] = { x, x + l, x + w - r, x + w }, ys[4] = { y, y + t, y + h - b, y + h };
	float us[4] = { 0, l, W - r, W }, vs[4] = { 0, t, H - b, H };
	for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++)
		blit_sub(tx, us[i], vs[j], us[i + 1], vs[j + 1], xs[i], ys[j], xs[i + 1] - xs[i], ys[j + 1] - ys[j], color);
}
static void draw_image_box(int f, float x, float y, float w, float h, unsigned color) {   /* stretched */
	if (f < 0 || f >= nfile) return;
	Tex *tx = get_tex(f); if (tx) draw_tex2(tx, x, y, w / files[f].ow, h / files[f].oh, color);
}
/* Readable focused text on the player's own dark menus. A game's hover colour assumes its own hover background
 * (PIG: gui.hover_color "#000" over a light button), and a transparent one ("#0000") is drawn opaque here, so a dark
 * or invisible hover text would vanish on our dark plate. Transparent -> the idle colour; dark (luma < 96) -> the
 * focus plate becomes light (the idle colour when that is light, else white) so the dark text stands out on it. */
static unsigned luma(unsigned c) { return ((c & 0xFF) * 299 + ((c >> 8) & 0xFF) * 587 + ((c >> 16) & 0xFF) * 114) / 1000; }
static unsigned focus_text_col(unsigned hover, unsigned idle) { return (hover >> 24) ? hover : idle; }
static unsigned focus_plate(unsigned text, unsigned dark_plate) {
	if (luma(text) >= 96) return dark_plate;
	unsigned idle = skin.idle_col;
	return ((idle >> 24) && luma(idle) >= 160 ? idle & 0xFFFFFF : 0xFFFFFF) | 0xE0000000;
}
static void focus_ring(float x, float y, float w, float h) {
	unsigned c = 0xE0FFFFFF;
	fill_rect(x - 1, y - 1, w + 2, 1, c); fill_rect(x - 1, y + h, w + 2, 1, c);
	fill_rect(x - 1, y, 1, h, c); fill_rect(x + w, y, 1, h, c);
}

/* Text size preference: a font held at the readability minimum swaps to its baked Small / Large variant */
static int fsz(int f) {
	if (prefs.textsize == 1) return f;
	for (int i = 0; i < nfvar; i++) if (fvar[i][0] == f) { int v = fvar[i][prefs.textsize == 0 ? 1 : 2]; return v >= 0 && v < MAXFONT && fonts[v].n ? v : f; }
	return f;
}
static void apply_text_size(void) {
	FD = fsz(FD0); FC = fsz(FC0);
	if (say_text >= 0 && say_buf[0]) { SayCol k = say_col(say_char, 0); int nv = say_char >= 0 && say_char < nchar && chars[say_char].nvl;   /* re-wrap the line on screen */
		say_font_cur = k.font; nlines = wrap(nv ? FD : k.font, say_buf, nv ? SCR_W - 48 : k.w, ls, le); say_page = 0; say_seg = say_buf; say_paginate(); }
}
