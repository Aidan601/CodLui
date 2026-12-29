// The whole library through its C interface: runs a HUD for some seconds and saves one frame as a bmp.
// example <game folder> <map> <module> <menu> <out.bmp> <stock scripts> <images> <fonts>, the last three split at ;
#include "../include/codlui.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>
#pragma comment(lib, "d3d11.lib")

using Microsoft::WRL::ComPtr;

static void Add(CodLui* ui, int kind, const char* list) { std::stringstream in(list); std::string s; while (std::getline(in, s, ';')) codlui_add_folder(ui, kind, s.c_str()); }

int main(int argc, char** argv)
{
    if (argc < 9) { printf("example <game folder> <map> <module> <menu> <out.bmp> <stock scripts> <images> <fonts>\n"); return 2; }
    const UINT w = 1920, h = 1080; ComPtr<ID3D11Device> device; ComPtr<ID3D11DeviceContext> context;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) return 1;
    ComPtr<ID3D11Texture2D> target, copy; ComPtr<ID3D11RenderTargetView> view;
    D3D11_TEXTURE2D_DESC d{}; d.Width = w; d.Height = h; d.MipLevels = d.ArraySize = 1; d.Format = DXGI_FORMAT_B8G8R8A8_UNORM; d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_RENDER_TARGET;
    device->CreateTexture2D(&d, nullptr, &target); device->CreateRenderTargetView(target.Get(), nullptr, &view);
    d.BindFlags = 0; d.Usage = D3D11_USAGE_STAGING; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; device->CreateTexture2D(&d, nullptr, &copy);

    CodLui* ui = codlui_create("t7", argv[2]);
    codlui_add_folder(ui, CODLUI_ROOT, argv[1]); codlui_add_folder(ui, CODLUI_SCRIPTS, (std::string(argv[1]) + "\\usermaps\\" + argv[2]).c_str()); codlui_add_folder(ui, CODLUI_SCRIPTS, (std::string(argv[1]) + "\\share\\raw").c_str());
    codlui_setting(ui, "startround", 1);
    Add(ui, CODLUI_STOCK_SCRIPTS, argv[6]); Add(ui, CODLUI_IMAGES, argv[7]); Add(ui, CODLUI_FONTS, argv[8]); codlui_wait_for_pictures(ui, 1);
    if (!codlui_start(ui, device.Get()) || !codlui_require(ui, argv[3]) || !codlui_show(ui, argv[4])) { printf("%s\n", codlui_error(ui)); codlui_destroy(ui); return 1; }

    // a player in round 1 with a pistol. The weapon comes before the HUD is visible, as in the game
    codlui_set_text(ui, "currentWeapon.weaponName", "MR6"); codlui_set_text(ui, "currentWeapon.viewmodelWeaponName", "pistol_standard_zm"); codlui_set_text(ui, "currentWeapon.equippedWeaponReference", "pistol_standard_zm"); codlui_set_text(ui, "currentWeapon.weapon", "pistol_standard_zm");
    codlui_set_number(ui, "currentWeapon.clipMaxAmmo", 8); codlui_set_number(ui, "currentWeapon.ammoInClip", 7); codlui_set_number(ui, "currentWeapon.ammoStock", 32); codlui_set_number(ui, "currentWeapon.ammoInDWClip", -1); codlui_set_number(ui, "currentWeapon.updateWeaponSelect", 1);
    codlui_run(ui, "for _, b in ipairs({ 'BIT_HUD_VISIBLE', 'BIT_WEAPON_HUD_VISIBLE' }) do Engine.SetModelValue(Engine.CreateModel(Engine.GetModelForController(0), 'UIVisibilityBit.' .. Enum.UIVisibilityBit[b]), 1) end", nullptr);
    codlui_set_bool(ui, "hudItems.playerSpawned", 1); codlui_set_number(ui, "gameScore.roundsPlayed", 2); codlui_set_number(ui, "PlayerList.0.playerScore", 1340);
    for (int i = 0; i < 360; ++i) codlui_tick(ui, 16.7f);

    const float grey[4] = { 0.16f, 0.17f, 0.19f, 1 }; context->ClearRenderTargetView(view.Get(), grey); context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
    codlui_draw(ui, context.Get(), 0, 0, float(w), float(h));
    context->CopyResource(copy.Get(), target.Get()); D3D11_MAPPED_SUBRESOURCE m; if (FAILED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &m))) return 1;
    BITMAPFILEHEADER file{}; BITMAPINFOHEADER info{}; info.biSize = sizeof info; info.biWidth = LONG(w); info.biHeight = -LONG(h); info.biPlanes = 1; info.biBitCount = 32;
    file.bfType = 0x4D42; file.bfOffBits = sizeof file + sizeof info; file.bfSize = file.bfOffBits + w * h * 4;
    if (FILE* f = fopen(argv[5], "wb")) { fwrite(&file, sizeof file, 1, f); fwrite(&info, sizeof info, 1, f); for (UINT y = 0; y < h; ++y) fwrite(static_cast<char*>(m.pData) + size_t(y) * m.RowPitch, 4, w, f); fclose(f); }
    context->Unmap(copy.Get(), 0);
    printf("%d elements, %d script errors\n", codlui_elements(ui), codlui_script_errors(ui)); for (int i = 0; i < codlui_script_errors(ui) && i < 20; ++i) printf("  %s\n", codlui_script_error(ui, i));
    const int bad = codlui_script_errors(ui); codlui_destroy(ui); return bad != 0;
}
