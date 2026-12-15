#include "osdwin.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
static HWND osd_wnd, osd_game; static char osd_text[128]; static HANDLE osd_ready;
#define WM_OSD (WM_APP + 1)
static LRESULT CALLBACK osd_proc(HWND h, UINT m, WPARAM wp, LPARAM lp){
    switch (m){
    case WM_OSD: {
        RECT r = { 0, 0, 1920, 1080 };
        if (osd_game) GetWindowRect(osd_game, &r);
        SetWindowPos(h, HWND_TOPMOST, r.left + 24, r.top + 24, 1100, 64, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(h, NULL, TRUE);
        SetTimer(h, 1, 2000, NULL);
        return 0; }
    case WM_TIMER: KillTimer(h, 1); ShowWindow(h, SW_HIDE); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT r; GetClientRect(h, &r);
        HBRUSH bk = CreateSolidBrush(RGB(0, 0, 0)); FillRect(dc, &r, bk); DeleteObject(bk);
        HFONT f = CreateFontA(44, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, NONANTIALIASED_QUALITY, 0, "Consolas");
        HGDIOBJ of = SelectObject(dc, f); SetBkMode(dc, TRANSPARENT);
        RECT s = r; OffsetRect(&s, 3, 3);
        SetTextColor(dc, RGB(1, 1, 1)); DrawTextA(dc, osd_text, -1, &s, DT_LEFT | DT_SINGLELINE);   /* shadow */
        SetTextColor(dc, RGB(80, 255, 80)); DrawTextA(dc, osd_text, -1, &r, DT_LEFT | DT_SINGLELINE);
        SelectObject(dc, of); DeleteObject(f); EndPaint(h, &ps); return 0; }
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    }
    return DefWindowProcA(h, m, wp, lp);
}
static DWORD WINAPI osd_thread(LPVOID p){
    (void)p;
    WNDCLASSA wc; memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = osd_proc; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "LowLagOSD";
    RegisterClassA(&wc);
    osd_wnd = CreateWindowExA(WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                              wc.lpszClassName, "", WS_POPUP, 0, 0, 1100, 64, NULL, NULL, wc.hInstance, NULL);
    if (osd_wnd) SetLayeredWindowAttributes(osd_wnd, RGB(0, 0, 0), 0, LWA_COLORKEY);   /* black = see-through */
    SetEvent(osd_ready);
    MSG m; while (GetMessageA(&m, NULL, 0, 0) > 0){ TranslateMessage(&m); DispatchMessageA(&m); }
    return 0;
}
int osdwin_show(void *game_hwnd, const char *text){
    if (!osd_ready){ osd_ready = CreateEventA(NULL, TRUE, FALSE, NULL);
        HANDLE t = CreateThread(NULL, 0, osd_thread, NULL, 0, NULL); if (t) CloseHandle(t);
        WaitForSingleObject(osd_ready, 1000); }
    if (!osd_wnd || !text) return 0;
    osd_game = (HWND)game_hwnd;
    strncpy(osd_text, text, sizeof osd_text - 1);
    PostMessageA(osd_wnd, WM_OSD, 0, 0);
    return 1;
}
#else
int osdwin_show(void *game_hwnd, const char *text){ (void)game_hwnd; (void)text; return 0; }
#endif
