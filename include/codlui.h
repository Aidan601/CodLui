/* CodLui: runs and draws the Lua HUDs of Call of Duty games outside the game.
   Text is UTF-8. A screen is 720 units high. Call one handle from one thread at a time.
   Functions that return int give 1 for yes and 0 for no, the reason is in codlui_error. */
#ifndef CODLUI_H
#define CODLUI_H

#if defined(CODLUI_STATIC)
#define CODLUI_API
#elif defined(CODLUI_BUILD)
#define CODLUI_API __declspec(dllexport)
#else
#define CODLUI_API __declspec(dllimport)
#endif

#ifdef __cplusplus
extern "C" {
#endif

struct ID3D11Device;
struct ID3D11DeviceContext;
typedef struct CodLui CodLui;

#define CODLUI_VERSION 1

enum CodLuiFolder
{
    CODLUI_ROOT = 0,          /* the game's folder, one */
    CODLUI_SCRIPTS = 1,       /* holds ui\..., a map's or mod's own scripts, the first folder wins */
    CODLUI_STOCK_SCRIPTS = 2, /* the game's extracted scripts, read after the ones above and repaired */
    CODLUI_IMAGES = 3,        /* pictures as png */
    CODLUI_FONTS = 4
};

/* The text of a name such as MENU_SCORE, or NULL to show the name. It has to live until the next call. */
typedef const char* (*CodLuiLocalize)(void* user, const char* name);
typedef void (*CodLuiPrint)(void* user, const char* text);

CODLUI_API int codlui_version(void);
CODLUI_API const char* codlui_game(int index);                      /* t7, ... then NULL */

CODLUI_API CodLui* codlui_create(const char* game, const char* map); /* NULL for a game it does not know */
CODLUI_API void codlui_destroy(CodLui* ui);

/* Before codlui_start */
CODLUI_API void codlui_add_folder(CodLui* ui, int kind, const char* path);
CODLUI_API void codlui_setting(CodLui* ui, const char* name, double value);   /* a game setting such as startround */
CODLUI_API void codlui_callbacks(CodLui* ui, CodLuiLocalize localize, CodLuiPrint print, void* user);
CODLUI_API void codlui_wait_for_pictures(CodLui* ui, int wait);     /* 1 reads pictures while drawing, for tools that save one frame */

/* Loads the game's LUI library. The device may be NULL, then nothing is drawn and text has no width. */
CODLUI_API int codlui_start(CodLui* ui, struct ID3D11Device* device);
CODLUI_API int codlui_require(CodLui* ui, const char* module);      /* ui.uieditor.menus.hud.T7Hud_zm_factory */
CODLUI_API int codlui_show(CodLui* ui, const char* menu);           /* T7Hud_zm_factory */

/* Models of the first controller, by path: currentWeapon.ammoInClip */
CODLUI_API void codlui_set_number(CodLui* ui, const char* path, double value);
CODLUI_API void codlui_set_text(CodLui* ui, const char* path, const char* value);
CODLUI_API void codlui_set_bool(CodLui* ui, const char* path, int value);

CODLUI_API int codlui_run(CodLui* ui, const char* code, const char** result);  /* result may be NULL, it lives until the next call */
CODLUI_API void codlui_tick(CodLui* ui, float ms);
/* Into the bound render target. The context's state comes back as it was. */
CODLUI_API void codlui_draw(CodLui* ui, struct ID3D11DeviceContext* context, float x, float y, float width, float height);

CODLUI_API const char* codlui_error(CodLui* ui);                    /* of the last call that gave 0 */
CODLUI_API int codlui_script_errors(CodLui* ui);
CODLUI_API const char* codlui_script_error(CodLui* ui, int index);
CODLUI_API int codlui_elements(CodLui* ui);

#ifdef __cplusplus
}
#endif
#endif
