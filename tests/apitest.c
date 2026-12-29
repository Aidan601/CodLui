/* The C interface without any game files */
#include "../include/codlui.h"
#include <stdio.h>
#include <string.h>

static int bad;
static void Check(int ok, const char* what) { printf("%s %s\n", ok ? "ok    " : "FAILED", what); if (!ok) ++bad; }

int main(void)
{
    const char* out = ""; CodLui* ui;
    Check(codlui_version() == CODLUI_VERSION, "version");
    Check(!strcmp(codlui_game(0), "t7") && !codlui_game(1), "list of games");
    Check(!codlui_create("t99", "zm_test"), "an unknown game is refused");
    ui = codlui_create("t7", "zm_test"); Check(ui != NULL, "create");
    codlui_set_number(ui, "currentWeapon.ammoInClip", 7);
    Check(!codlui_run(ui, "return 1", &out), "no script runs before the start"); codlui_tick(ui, 16);
    Check(!codlui_show(ui, "None") && !codlui_require(ui, "ui.none"), "no menu before the start");
    codlui_add_folder(ui, CODLUI_STOCK_SCRIPTS, "no\\such\\folder");
    Check(!codlui_start(ui, NULL) && *codlui_error(ui), codlui_error(ui));
    Check(codlui_run(ui, "return Engine.GetModelValue(Engine.GetModel(Engine.GetModelForController(0), 'currentWeapon.ammoInClip'))", &out) && !strcmp(out, "7"), "a model set before the start");
    Check(codlui_run(ui, "return tostring(io) .. tostring(os)", &out) && !strcmp(out, "nilnil"), "scripts have no files and no processes");
    Check(!codlui_run(ui, "return nothere.x", &out) && *codlui_error(ui), "a script error is reported");
    Check(!codlui_start(ui, NULL), "a second start is refused");
    codlui_destroy(ui); codlui_destroy(NULL); codlui_tick(NULL, 1);
    printf("%d failed\n", bad); return bad != 0;
}
