/* Game patch: OunceRecomp's own settings as rows of the game's Options screen, with no game file changed.

   The screen (UISystemOptionScreen, the pause menu's and the title's Options) makes one row per entry of the option
   table, the parsed UI/OptionSetTable bgyml that hangs off the game's UI singleton (+0x500: a count and an array of
   0x28-byte entries), cloning a template part of its layout by the entry's ButtonType. Before it builds its rows
   (ui_option_screen_build_rows), the table here is the game's entries followed by a separator and one left/right
   choice row per setting, in guest memory of ours; the game then makes, places, focuses and scrolls them itself.

   Our rows have OptionType 18 and up (one per setting; the game's run 0..17). The game's lookups by OptionType are
   bounds-checked (an empty name above 17), its sequence takes the selected type as a number that none of its branches
   asks for, and an entry's value key is 0, which the game data reader and writer refuse: nothing of ours enters
   OptionData or the game's option save. What the game reads from its message file for a row, the title, the
   choice's text and the help line, is set here instead from texts in guest memory of ours (a text pane keeps the
   pointer it is given). The choice's index (+0x5c) is ours: put in before the row's setup, which then sets its arrows
   by it, and taken whenever the row shows a new one (each step and decide ends in ui_option_choice_row_set_text).

   "Default Settings" (Y) resets the game's own options and leaves ours: they are the host's settings, kept in the options
   file, not part of the game's option save.

   Check that it applies: the line "settings: <n> rows of ours after the game's <m>" when the screen first opens, and
   "settings: <key> = <choice>, kept in <file>" at each change. */
#include "patches.h"
#include <stddef.h>
#include <string.h>
#include "os.h"
#include "upscale.h"
#include "image_symbols.h"

/* (the UI singleton g_ui_singleton: ui_option_screen_build_rows; the bound texts' names g_str_t_option (a choice row's
   title), g_str_t_text (its choice), g_str_t_caption (the screen's help line): image_symbols.h) */
GUEST_FN(0x80a87d30, none, ui_layout_set_bound_text, as(x0, uint64_t, layout), as(x1, uint64_t, name), as(x2, uint64_t, ref),
         as(x3, uint64_t, a3), as(x4, uint64_t, a4));
GUEST_FN(0x833ef590, none, ui_option_choice_row_setup, as(x0, uint64_t, row), as(x1, uint64_t, entry), as(x2, uint64_t, flag));
enum { TYPE_OURS = 18, BUTTON_CHOICE = 1, BUTTON_SEPARATOR = 3 };

typedef struct __attribute__((may_alias)) {
    int32_t count;
    uint32_t _4;
    uint64_t rows;
    uint32_t focused_type;   /* (+0x10: the OptionType focused last) */
} OptionTable;
typedef struct __attribute__((may_alias)) {
    uint32_t type;      /* OptionType */
    uint32_t button;    /* ButtonType: 0 toggle, 1 choice, 2 button, 3 separator */
    uint32_t _8, _c;
    uint32_t choices;   /* +0x10: the choices' count (the arrows' ends) */
    uint32_t _14;
    uint64_t choice;    /* +0x18: their enum values (only the game data writer reads them) */
    uint32_t key;       /* +0x20: the value's game data key (0: none) */
    uint32_t check;     /* +0x24: the game data bool that shows the row (0: always) */
} OptionRow;
_Static_assert(sizeof(OptionRow) == 0x28 && offsetof(OptionRow, choices) == 0x10 && offsetof(OptionRow, choice) == 0x18 &&
                   offsetof(OptionRow, key) == 0x20 && offsetof(OptionRow, check) == 0x24, "the option table's entry");
/* a choice row object (ui_option_choice_row_setup): its part layout, its OptionType, the index shown */
typedef struct __attribute__((may_alias)) {
    uint8_t _0[0x20];
    uint64_t layout;   /* +0x20 */
    uint8_t _28[0x30];
    uint32_t type;     /* +0x58 */
    int32_t index;     /* +0x5c */
} ChoiceRow;
_Static_assert(offsetof(ChoiceRow, layout) == 0x20 && offsetof(ChoiceRow, type) == 0x58 && offsetof(ChoiceRow, index) == 0x5c,
               "the choice row");

/* The rows: an enum or bool setting each (renderer/api/settings.h), its choices in the setting's order (a bool's: Off,
   On). A row offers the choices its setting allows now (offer): the Upscaler row the game's network only while the
   chosen render scale is at most 100% (hos_upscaler_allows), so the settings never pair it with a frame larger than
   the output. The row's index is a place in that list; the entry's choice count (+0x10, which the row's step reads
   each time) follows it */
enum { MAX_CHOICES = 9, ROW_FRAME_RATE = 0, ROW_RENDER_SCALE, ROW_UPSCALER };
typedef struct {
    setting_id id;
    const char *title, *caption;
    int count;
    const char *choice[MAX_CHOICES];
} Setting;
static const Setting settings[] = {
    {SET_FRAME_RATE, "Frame Rate", "Sets the frame rate cap.\nVSync matches the display's refresh rate.", 4, {"30", "60", "120", "VSync"}},
    {SET_RENDER_SCALE, "Render Resolution",
     "Sets the 3D resolution relative to the output.\nAbove the starting value, applies after a restart.",
     9, {"50%", "58%", "67%", "75%", "80%", "83%", "100%", "150%", "200%"}},
    {SET_UPSCALER, "Upscaler", "Sets how the 3D is scaled to the output.\nThe game's own works up to 100%.", 3,
     {"Game", "Bilinear", "Catmull-Rom"}},
    {SET_SHADOW_RESOLUTION, "Shadow Resolution",
     "Sets the resolution of the sun's and moon's shadows.\nAbove the starting value, applies after a restart.", 4,
     {"50%", "100%", "200%", "400%"}},
    {SET_LOCAL_SHADOW_RESOLUTION, "Light Shadow Resolution",
     "Sets the resolution of the shadows of lamps and torches.\nAbove the starting value, applies after a restart.", 4,
     {"50%", "100%", "200%", "400%"}},
    {SET_ANISOTROPIC_FILTERING, "Anisotropic Filtering", "Sharpens textures seen at an angle.\nGame keeps the game's filtering.", 5,
     {"Game", "2x", "4x", "8x", "16x"}},
    {SET_TEXTURE_LOD_BIAS, "Texture Sharpness",
     "Shifts the textures' detail level.\nBelow 0 is sharper but may shimmer; 0 is the game's.", 5, {"-1", "-0.5", "0", "+0.5", "+1"}},
    {SET_BLOOM, "Bloom", "Turns the glow around bright lights on or off.", 2, {"Off", "On"}},
    {SET_DEPTH_OF_FIELD, "Depth of Field", "Turns the blur of the distance on or off.", 2, {"Off", "On"}},
    {SET_FIELD_OF_VIEW, "Field of View", "Sets how wide the camera sees.\n100% is the game's.", 7,
     {"80%", "90%", "100%", "110%", "120%", "130%", "140%"}},
};
enum { N = sizeof settings / sizeof *settings };
float hos_render_scale_chosen(void);   /* (frame_rate.c: render_scale's value) */

/* a text in guest memory of ours: kept for as long as the game runs, as the panes keep the pointer */
typedef struct { uint64_t at; uint32_t bytes; } Text;
static struct { Text title, caption, choice[MAX_CHOICES]; } texts[N];
static uint64_t our_rows;   /* (the table's entries while they are ours) */
static uint64_t entry_of[N], row_of[N];   /* (each row's table entry, and its row object once set up) */
static struct { int n, value[MAX_CHOICES]; } offered[N];

/* the choices row i offers now, into offered[i] and its entry's count */
static void offer(int i) {
    int n = 0;
    for (int v = 0; v < settings[i].count; v++)
        if (i != ROW_UPSCALER || hos_upscaler_allows((hos_upscaler)v, hos_render_scale_chosen())) offered[i].value[n++] = v;
    offered[i].n = n;
    if (entry_of[i]) ((OptionRow *)GP(entry_of[i]))->choices = (uint32_t)n;
}
/* the place of the setting's value in the row's list */
static int place(int i) {
    const int v = (int)setting_int(settings[i].id);
    for (int k = 0; k < offered[i].n; k++)
        if (offered[i].value[k] == v) return k;
    hos_fatal(NULL, "settings: %s's value %d is not one the row offers", settings[i].title, v);
    return 0;
}

static Text text(const char *s) {
    const size_t n = strlen(s);
    const uint64_t at = hos_sys_alloc(n + 1, 8);
    memcpy(GP(at), s, n + 1);
    return (Text){at, (uint32_t)n};
}

/* the ours of a row's OptionType, -1 for the game's */
static int ours(uint32_t type) { return type >= TYPE_OURS && type < TYPE_OURS + N ? (int)(type - TYPE_OURS) : -1; }

/* sets one bound text pane of a layout to t: a message reference {text, bytes, attribute -1} on the guest stack
   under sp, the call on the stack under it */
static void set_text(uint64_t sp, uint64_t layout, uint64_t name, Text t) {
    const uint64_t ref = (sp - 0x20) & ~15ull;
    G64(ref) = t.at, G64(ref + 8) = t.bytes, G64(ref + 16) = ~0ull;
    ui_layout_set_bound_text_sp(ref - 0x20, layout, name, ref, 1, 0);
}

/* ui_option_screen_build_rows: the table is the game's entries, a separator, then ours */
PATCH_AT(0x834211c0, word(0xd503237f), before, none, settings_rows) {   /* pacibsp */
    static os_mutex lock = OS_MUTEX_INIT;
    os_mutex_lock(&lock);
    OptionTable *t = (OptionTable *)GP(G64(g_ui_singleton + 0x500));
    if (t->rows != our_rows) {
        const OptionRow *game = (const OptionRow *)GP(t->rows);
        const OptionRow *separator = NULL, *choice = NULL;
        for (int i = 0; i < t->count; i++) {
            if (game[i].button == BUTTON_SEPARATOR && !separator) separator = &game[i];
            if (game[i].button == BUTTON_CHOICE && !choice) choice = &game[i];
            if (ours(game[i].type) >= 0) hos_fatal(NULL, "settings: the game's option table has OptionType %u", game[i].type);
        }
        if (!separator || !choice) hos_fatal(NULL, "settings: the game's option table has no separator or no choice row");
        const int n = t->count + 1 + N;
        const uint64_t rows = hos_sys_alloc(n * sizeof(OptionRow), 8);
        OptionRow *r = (OptionRow *)GP(rows);
        memcpy(r, game, t->count * sizeof(OptionRow));
        r[t->count] = *separator;
        r[t->count].check = 0;
        for (int i = 0; i < N; i++) {
            OptionRow *o = &r[t->count + 1 + i];
            *o = *choice;
            o->type = TYPE_OURS + i, o->key = 0, o->check = 0;
            o->choice = hos_sys_alloc(MAX_CHOICES * 4, 8);   /* (zeros: the writer, refused at key 0, is all that reads them) */
            entry_of[i] = rows + (uint64_t)(t->count + 1 + i) * sizeof(OptionRow);
            offer(i);
            if (!texts[i].title.at) {
                texts[i].title = text(settings[i].title), texts[i].caption = text(settings[i].caption);
                for (int k = 0; k < settings[i].count; k++) texts[i].choice[k] = text(settings[i].choice[k]);
            }
        }
        hos_log("settings: %d rows of ours after the game's %d", N + 1, t->count);
        our_rows = rows;
        __atomic_store_n(&t->rows, rows, __ATOMIC_RELEASE);   /* (the entries first: the game's own come first in ours) */
        __atomic_store_n(&t->count, n, __ATOMIC_RELEASE);
    }
    os_mutex_unlock(&lock);
}

/* ui_option_choice_row_setup(row, entry, flag): ours gets its index before the setup and its title after */
PATCH_FUNC(0x833ef590, word(0xd503237f), body(0xcd0005f327864f67), aapcs, none, settings_choice_setup, orig,
           guest(0x80a87d30), sp, as(x0, row), as(x1, entry), as(x2, flag)) {
    ChoiceRow *r = (ChoiceRow *)GP(row);
    const int i = ours(((const OptionRow *)GP(entry))->type);
    if (i >= 0) offer(i), r->index = place(i), row_of[i] = row;
    guest_orig(orig, row, entry, flag);
    if (i >= 0) set_text(sp, r->layout, (uint64_t)(uintptr_t)g_str_t_option, texts[i].title);
}

/* ui_option_choice_row_set_text(row): ours shows its choice, and a new index is the setting's new value (written to the
   options file: runtime/settings.c) */
PATCH_FUNC(0x833ef7f0, word(0xd503237f), body(0x2e2f49591b6a8d04), aapcs, none, settings_choice_text, orig,
           guest(0x80a87d30, 0x833ef590), sp, as(x0, row)) {
    const ChoiceRow *r = (const ChoiceRow *)GP(row);
    const int i = ours(r->type);
    if (i < 0) {
        guest_orig(orig, row);
        return;
    }
    const Setting *s = &settings[i];
    if (r->index < 0 || r->index >= offered[i].n) hos_fatal(NULL, "settings: %s's row shows choice %d", s->title, r->index);
    const int v = offered[i].value[r->index];
    if (setting_int(s->id) != v) {
        setting_write_int(s->id, v);
        if (i == ROW_RENDER_SCALE) {   /* (the Upscaler row's choices follow the scale: the game's network up to 100%) */
            offer(ROW_UPSCALER);
            if (!hos_upscaler_allows(hos_upscaler_get(), hos_render_scale_chosen())) hos_upscaler_set(HOS_UPSCALER_BILINEAR);
            if (row_of[ROW_UPSCALER])   /* (its setup again: its place, arrows and text) */
                ui_option_choice_row_setup_sp((sp - 0x40) & ~15ull, row_of[ROW_UPSCALER], entry_of[ROW_UPSCALER], 0);
        }
    }
    set_text(sp, r->layout, (uint64_t)(uintptr_t)g_str_t_text, texts[i].choice[v]);
}

/* ui_option_screen_set_caption(screen, type): the help line of ours */
PATCH_FUNC(0x834231d0, word(0xd503237f), body(0xfcd6422451b87fe6), aapcs, none, settings_caption, orig, guest(0x80a87d30),
           sp, as(x0, screen), as(w1, type)) {
    const int i = ours(type);
    if (i < 0) {
        guest_orig(orig, screen, type);
        return;
    }
    set_text(sp, G64(screen + 0x28), (uint64_t)(uintptr_t)g_str_t_caption, texts[i].caption);
}
