/* The game lists as grids of pictures (2026-12-20, the tester's request, the
 * user's design: docs in apps/emu-src/mockups/). App setting "Game lists"
 * (config/emu.cfg game_lists=): Names (the list as before), Screenshots (3 x 2,
 * each game's .shot tile, its name under it) or Box art (4 x 2, portrait, each
 * game's .box tile). Tiles are in art/<system>/<game>.shot and .box on the card
 * (photos.h); in each mode the other kind stands in, then a plain tile with the
 * game's name. The chosen game's name is in the line under the grid. Included by
 * retro.c before the game lists; static, as everything there. */

typedef struct { const char *sys, *name; int fav; } GridItem;   /* fav: 0 no, 1 yes, 2 just taken out */

typedef struct {
    int cols, rows, bw, bh, cw, ch, x0, names;
    const char *first, *second;             /* the tile kinds, in order */
} GridLook;

static const GridLook grid_looks[LIST_N] = {
    [LIST_SHOTS] = {3, 2, TILE_SHOT_W, TILE_SHOT_H, 104, 94, 12, 1, "shot", "box"},
    [LIST_BOXES] = {4, 2, TILE_BOX_W, TILE_BOX_H, 76, 93, 14, 0, "box", "shot"},
};

/* the tiles on the screen, kept while they stay there */
#define GRID_CELLS 8
static struct { char key[320]; int w, h, has; uint8_t px[TILE_SHOT_W * TILE_BOX_H * 3]; } grid_cell[GRID_CELLS];

static int tile_load(const char *path, uint8_t *bgr, int max_px, int *w, int *h)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    uint8_t hd[12];
    int ok = 0;
    if (fread(hd, 1, 12, f) == 12 && !memcmp(hd, "BTL1", 4)) {
        int tw = hd[4] | hd[5] << 8, th = hd[6] | hd[7] << 8;
        static uint8_t raw[TILE_SHOT_W * TILE_BOX_H * 2];
        if (tw > 0 && th > 0 && tw * th <= max_px && (size_t)tw * th * 2 <= sizeof raw &&
            fread(raw, 2, (size_t)tw * th, f) == (size_t)tw * th) {
            for (int i = 0; i < tw * th; i++) {
                unsigned v = raw[i * 2] | raw[i * 2 + 1] << 8, r = v >> 11, g = (v >> 5) & 63, b = v & 31;
                bgr[i * 3] = (uint8_t)(b << 3 | b >> 2), bgr[i * 3 + 1] = (uint8_t)(g << 2 | g >> 4), bgr[i * 3 + 2] = (uint8_t)(r << 3 | r >> 2);
            }
            *w = tw, *h = th, ok = 1;
        }
    }
    fclose(f);
    return ok;
}

/* the game's name for its pictures and saves: the file's name without its
   extension; a folder game (Cave Story) keeps its folder's whole name */
static void art_game(const char *sys, const char *name, char *out, size_t n)
{
    char p[900];
    snprintf(out, n, "%s", name);
    snprintf(p, sizeof p, "%s/roms/%s/%s", root_dir, sys, name);
    char *dot = strrchr(out, '.');
    if (dot && dot != out && !is_dir(p)) *dot = 0;
}

/* a cell's picture, from the card the first time it is shown there */
static void grid_cell_load(int c, const GridLook *lk, const GridItem *it)
{
    char key[320], game[300], path[900];
    snprintf(key, sizeof key, "%d %s/%s", (int)(lk - grid_looks), it->sys, it->name);
    if (!strcmp(grid_cell[c].key, key)) return;
    snprintf(grid_cell[c].key, sizeof grid_cell[c].key, "%s", key);
    grid_cell[c].has = 0;
    art_game(it->sys, it->name, game, sizeof game);
    static uint8_t t[TILE_SHOT_W * TILE_BOX_H * 3];
    int tw, th, got = 0;
    for (int k = 0; k < 2 && !got; k++) {
        art_path(path, sizeof path, it->sys, game, k ? lk->second : lk->first);
        got = tile_load(path, t, TILE_SHOT_W * TILE_BOX_H, &tw, &th);
    }
    if (!got) return;
    int w, h;
    fit_size(tw, th, lk->bw, lk->bh, &w, &h);
    pic_scale(t, tw, th, tw * 3, grid_cell[c].px, w, h, w * 3);   /* the same size: a copy */
    grid_cell[c].w = w, grid_cell[c].h = h, grid_cell[c].has = 1;
}

static int wrap_line(const char **s, char *out, int max)    /* the next line of up to max letters, at a space if it can */
{
    while (**s == ' ') (*s)++;
    int n = (int)strlen(*s);
    if (!n) return 0;
    int take = n <= max ? n : max;
    if (n > max) {
        int sp = take;
        while (sp > 0 && (*s)[sp] != ' ') sp--;
        if (sp > max / 3) take = sp;
    }
    memcpy(out, *s, (size_t)take), out[take] = 0;
    *s += take;
    return 1;
}

static void grid_draw(const GridLook *lk, const GridItem *items, int n, int sel, int top, const char *sys_label)
{
    int page = lk->cols * lk->rows;
    for (int k = 0; k < page && top + k < n; k++) {
        const GridItem *it = &items[top + k];
        int x = lk->x0 + (k % lk->cols) * lk->cw, y = 28 + (k / lk->cols) * lk->ch, on = top + k == sel;
        grid_cell_load(k, lk, it);
        fill(x, y, lk->bw, lk->bh, 0x050a04);
        if (grid_cell[k].has) {
            int w = grid_cell[k].w, h = grid_cell[k].h, px = x + (lk->bw - w) / 2, py = y + (lk->bh - h) / 2;
            for (int r = 0; r < h; r++) memcpy(cv + (py + r) * cv_stride + px * 3, grid_cell[k].px + r * w * 3, (size_t)w * 3);
        } else {                            /* no picture: the name, on a plain tile */
            char game[300], line[40], lines[5][40];
            art_game(it->sys, it->name, game, sizeof game);
            fill(x, y, lk->bw, lk->bh, 0x16240f);
            int max = (lk->bw - 6) / FONT12_W, nl = 0, most = (lk->bh - 18) / 13;
            const char *s = game;
            while (nl < most && wrap_line(&s, line, max)) snprintf(lines[nl++], sizeof lines[0], "%s", line);
            int ty = y + (lk->bh - 14 - 13 * nl) / 2;
            for (int i = 0; i < nl; i++) small(x + (lk->bw - (int)strlen(lines[i]) * FONT12_W) / 2, ty + i * 13, lines[i], C_TEXT);
            char tag[8];
            snprintf(tag, sizeof tag, "%s", it->sys);
            for (char *c = tag; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
            small(x + (lk->bw - (int)strlen(tag) * FONT12_W) / 2, y + lk->bh - 14, tag, C_DIM);
        }
        if (it->fav) star(x + lk->bw - 12, y + 3, 0x000000), star(x + lk->bw - 13, y + 2, it->fav == 1 ? C_STAR : C_UNSTAR);   /* shadowed: seen on any picture */
        uint32_t c = on ? C_HEAD : C_BAR;
        int t = on ? 2 : 1;
        fill(x - t, y - t, lk->bw + 2 * t, t, c), fill(x - t, y + lk->bh, lk->bw + 2 * t, t, c);
        fill(x - t, y, t, lk->bh, c), fill(x + lk->bw, y, t, lk->bh, c);
        if (lk->names) {                    /* its name under it, cut to fit */
            char game[300], nm[24];
            art_game(it->sys, it->name, game, sizeof game);
            int max = (lk->bw + 4) / FONT12_W;
            if ((int)strlen(game) > max) snprintf(nm, sizeof nm, "%.*s.", max - 1, game);
            else snprintf(nm, sizeof nm, "%.23s", game);
            if (on) fill(x - 2, y + lk->bh + 3, lk->bw + 4, 14, C_BAR);
            small(x + (lk->bw - (int)strlen(nm) * FONT12_W) / 2, y + lk->bh + 4, nm, on ? 0xffffff : C_TEXT);
        }
    }
    /* the line under the grid: the chosen game's whole name (and system), its place at the right */
    char where[32], name[300], line[340];
    snprintf(where, sizeof where, "%d/%d", sel + 1, n);
    int wx = SCR_W - 8 - (int)strlen(where) * FONT12_W;
    art_game(items[sel].sys, items[sel].name, name, sizeof name);
    if (sys_label) snprintf(line, sizeof line, "%s  (%s)", name, sys_label);
    else snprintf(line, sizeof line, "%s", name);
    fill(8, 217, SCR_W - 16, 11, C_BG);
    text_f(0, 8, 217, line, 0xffffff, 8, wx - 6);
    small(wx, 217, where, C_DIM);
}

/* a move in the grid: the arrows by one and by a row, L and R by a screenful;
   top follows by whole rows */
static int grid_move(const GridLook *lk, int n, int *sel, int *top)
{
    int old = *sel, page = lk->cols * lk->rows;
    if (repeat & K_RIGHT) (*sel)++;
    if (repeat & K_LEFT) (*sel)--;
    if (repeat & K_DOWN) *sel = *sel + lk->cols < n ? *sel + lk->cols : (*sel / lk->cols < (n - 1) / lk->cols ? n - 1 : *sel);
    if (repeat & K_UP) *sel -= *sel >= lk->cols ? lk->cols : 0;
    if (repeat & K_L) *sel -= page;
    if (repeat & K_R) *sel += page;
    if (*sel > n - 1) *sel = n - 1;
    if (*sel < 0) *sel = 0;
    if (*sel < *top) *top = *sel - *sel % lk->cols;
    if (*sel >= *top + page) *top = (*sel / lk->cols - lk->rows + 1) * lk->cols;
    return *sel != old;
}
