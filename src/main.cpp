#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <string>
#include <vector>

#include "config.h"
#include "renderer.h"
#include "resource.h"

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "shell32.lib")
#endif

namespace {

constexpr wchar_t kAppName[] = L"准星助手";
constexpr wchar_t kControllerClass[] = L"CrosshairOverlay.Controller";
constexpr wchar_t kOverlayClass[] = L"CrosshairOverlay.Overlay";
constexpr wchar_t kSettingsClass[] = L"CrosshairOverlay.Settings";
constexpr wchar_t kPreviewClass[] = L"CrosshairOverlay.Preview";
constexpr wchar_t kMutexName[] = L"Local\\CrosshairOverlay.App.SingleInstance";

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kOpenSettingsMessage = WM_APP + 2;
constexpr UINT kTrayIconId = 1;
constexpr UINT_PTR kTopmostTimerId = 1;
constexpr UINT kTopmostIntervalMs = 1500;
constexpr int kBaseClientWidth = 560;
constexpr int kBaseClientHeight = 536;

constexpr int IDC_CH_PREVIEW = 2001;
constexpr int IDC_CH_SHAPE = 2002;
constexpr int IDC_CH_MONITOR = 2003;
constexpr int IDC_CH_SIZE = 2004;
constexpr int IDC_CH_SIZE_VAL = 2005;
constexpr int IDC_CH_THICKNESS = 2006;
constexpr int IDC_CH_THICKNESS_VAL = 2007;
constexpr int IDC_CH_GAP = 2008;
constexpr int IDC_CH_GAP_VAL = 2009;
constexpr int IDC_CH_OPACITY = 2010;
constexpr int IDC_CH_OPACITY_VAL = 2011;
constexpr int IDC_CH_COLOR = 2012;
constexpr int IDC_CH_OUTLINE = 2013;
constexpr int IDC_CH_OUTLINE_COLOR = 2014;
constexpr int IDC_CH_RESTORE = 2015;
constexpr int IDC_CH_NOTE = 2016;

constexpr UINT IDM_SETTINGS = 4001;
constexpr UINT IDM_TOGGLE = 4002;
constexpr UINT IDM_EXIT = 4003;

struct MonitorDesc {
    HMONITOR handle = nullptr;
    RECT rect = {};
    bool primary = false;
    std::wstring device;
    std::wstring label;
};

struct AppState {
    HINSTANCE instance = nullptr;
    HWND controller = nullptr;
    HWND overlay = nullptr;
    HWND settings = nullptr;
    HWND preview = nullptr;
    HFONT uiFont = nullptr;
    HFONT smallFont = nullptr;
    HICON appIconLarge = nullptr;
    HICON appIconSmall = nullptr;
    UINT taskbarCreated = 0;
    UINT_PTR topmostTimer = 0;
    bool trayAdded = false;
    bool updatingUi = false;
    bool exiting = false;
    int dpi = 96;
    appcfg::Config config = {};
    appcfg::Config saved = {};
    appcfg::Config snapshot = {};
    std::vector<MonitorDesc> monitors;
};

AppState g;

int Scale(int value) {
    return MulDiv(value, g.dpi, 96);
}

std::uint32_t ColorRefToRgb(COLORREF color) {
    return (static_cast<std::uint32_t>(GetRValue(color)) << 16) |
           (static_cast<std::uint32_t>(GetGValue(color)) << 8) |
           static_cast<std::uint32_t>(GetBValue(color));
}

COLORREF RgbToColorRef(std::uint32_t color) {
    return RGB((color >> 16) & 0xFFu, (color >> 8) & 0xFFu, color & 0xFFu);
}

std::wstring HexColor(std::uint32_t color) {
    wchar_t buffer[16] = {};
    std::swprintf(buffer, std::size(buffer), L"#%06X", color & 0x00FFFFFFu);
    return buffer;
}

bool IsDarkColor(std::uint32_t color) {
    const int red = static_cast<int>((color >> 16) & 0xFFu);
    const int green = static_cast<int>((color >> 8) & 0xFFu);
    const int blue = static_cast<int>(color & 0xFFu);
    return (red * 299 + green * 587 + blue * 114) / 1000 < 135;
}

ch::RenderParams MakeRenderParams() {
    ch::RenderParams p;
    p.shape = g.config.shape;
    p.size = g.config.size;
    p.thickness = g.config.thickness;
    p.gap = g.config.gap;
    p.opacity = g.config.opacity;
    p.color = static_cast<std::uint32_t>(g.config.color) & 0x00FFFFFFu;
    p.outline = g.config.outline;
    p.outlineColor = static_cast<std::uint32_t>(g.config.outlineColor) & 0x00FFFFFFu;
    return p;
}

HFONT CreateAppFont(int pointSize, int weight) {
    LOGFONTW logFont = {};
    logFont.lfHeight = -MulDiv(pointSize, g.dpi, 72);
    logFont.lfWeight = weight;
    logFont.lfCharSet = DEFAULT_CHARSET;
    logFont.lfOutPrecision = OUT_DEFAULT_PRECIS;
    logFont.lfClipPrecision = CLIP_DEFAULT_PRECIS;
    logFont.lfQuality = CLEARTYPE_QUALITY;
    logFont.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
    lstrcpynW(logFont.lfFaceName, L"Microsoft YaHei UI", LF_FACESIZE);

    HFONT font = CreateFontIndirectW(&logFont);
    if (font == nullptr) {
        lstrcpynW(logFont.lfFaceName, L"Segoe UI", LF_FACESIZE);
        font = CreateFontIndirectW(&logFont);
    }
    return font;
}

void CreateFonts() {
    g.uiFont = CreateAppFont(9, FW_NORMAL);
    g.smallFont = CreateAppFont(8, FW_NORMAL);
}

void FillRectColor(HDC dc, const RECT& rect, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    if (brush != nullptr) {
        FillRect(dc, &rect, brush);
        DeleteObject(brush);
    }
}

BOOL CALLBACK EnumMonitorProc(HMONITOR monitor, HDC, LPRECT, LPARAM data) {
    auto* monitors = reinterpret_cast<std::vector<MonitorDesc>*>(data);
    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) {
        return TRUE;
    }

    MonitorDesc desc;
    desc.handle = monitor;
    desc.rect = info.rcMonitor;
    desc.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
    desc.device = info.szDevice;

    const int width = info.rcMonitor.right - info.rcMonitor.left;
    const int height = info.rcMonitor.bottom - info.rcMonitor.top;
    wchar_t label[256] = {};
    std::swprintf(
        label,
        std::size(label),
        L"显示器 %d · %d×%d%s",
        static_cast<int>(monitors->size()) + 1,
        width,
        height,
        desc.primary ? L"（主）" : L"");
    desc.label = label;

    monitors->push_back(std::move(desc));
    return TRUE;
}

void RefreshMonitors() {
    g.monitors.clear();
    EnumDisplayMonitors(nullptr, nullptr, EnumMonitorProc, reinterpret_cast<LPARAM>(&g.monitors));
}

const MonitorDesc* FindMonitorForDevice(const std::wstring& device) {
    for (const MonitorDesc& monitor : g.monitors) {
        if (!device.empty() && monitor.device == device) {
            return &monitor;
        }
    }
    for (const MonitorDesc& monitor : g.monitors) {
        if (monitor.primary) {
            return &monitor;
        }
    }
    return g.monitors.empty() ? nullptr : &g.monitors.front();
}

void DrawImageWithAlpha(HDC destination, int x, int y, const ch::Image& image) {
    if (image.width <= 0 || image.height <= 0 || image.pixels.empty()) {
        return;
    }

    BITMAPINFO bitmapInfo = {};
    bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmapInfo.bmiHeader.biWidth = image.width;
    bitmapInfo.bmiHeader.biHeight = -image.height;
    bitmapInfo.bmiHeader.biPlanes = 1;
    bitmapInfo.bmiHeader.biBitCount = 32;
    bitmapInfo.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(
        destination, &bitmapInfo, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitmap == nullptr || bits == nullptr) {
        if (bitmap != nullptr) {
            DeleteObject(bitmap);
        }
        return;
    }

    std::memcpy(
        bits,
        image.pixels.data(),
        image.pixels.size() * sizeof(std::uint32_t));

    HDC memoryDc = CreateCompatibleDC(destination);
    if (memoryDc != nullptr) {
        HGDIOBJ oldBitmap = SelectObject(memoryDc, bitmap);
        BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        AlphaBlend(
            destination,
            x,
            y,
            image.width,
            image.height,
            memoryDc,
            0,
            0,
            image.width,
            image.height,
            blend);
        SelectObject(memoryDc, oldBitmap);
        DeleteDC(memoryDc);
    }

    DeleteObject(bitmap);
}

void EnsureTopmost() {
    if (g.overlay != nullptr && g.config.visible && IsWindowVisible(g.overlay)) {
        SetWindowPos(
            g.overlay,
            HWND_TOPMOST,
            0,
            0,
            0,
            0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void RefreshOverlay() {
    if (g.overlay == nullptr) {
        return;
    }

    if (!g.config.visible) {
        ShowWindow(g.overlay, SW_HIDE);
        return;
    }

    const MonitorDesc* monitor = FindMonitorForDevice(g.config.monitorDevice);
    if (monitor == nullptr) {
        ShowWindow(g.overlay, SW_HIDE);
        return;
    }

    const ch::Image image = ch::Render(MakeRenderParams());
    if (image.width <= 0 || image.height <= 0) {
        return;
    }

    const int centerX = monitor->rect.left + (monitor->rect.right - monitor->rect.left) / 2;
    const int centerY = monitor->rect.top + (monitor->rect.bottom - monitor->rect.top) / 2;
    POINT destination = { centerX - image.width / 2, centerY - image.height / 2 };
    SIZE size = { image.width, image.height };
    POINT source = { 0, 0 };

    HDC screenDc = GetDC(nullptr);
    if (screenDc == nullptr) {
        return;
    }

    BITMAPINFO bitmapInfo = {};
    bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmapInfo.bmiHeader.biWidth = image.width;
    bitmapInfo.bmiHeader.biHeight = -image.height;
    bitmapInfo.bmiHeader.biPlanes = 1;
    bitmapInfo.bmiHeader.biBitCount = 32;
    bitmapInfo.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(
        screenDc, &bitmapInfo, DIB_RGB_COLORS, &bits, nullptr, 0);
    HDC memoryDc = CreateCompatibleDC(screenDc);

    if (bitmap != nullptr && bits != nullptr && memoryDc != nullptr) {
        std::memcpy(
            bits,
            image.pixels.data(),
            image.pixels.size() * sizeof(std::uint32_t));

        HGDIOBJ oldBitmap = SelectObject(memoryDc, bitmap);
        BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        const BOOL updated = UpdateLayeredWindow(
            g.overlay,
            screenDc,
            &destination,
            &size,
            memoryDc,
            &source,
            0,
            &blend,
            ULW_ALPHA);
        SelectObject(memoryDc, oldBitmap);

        if (updated) {
            // Explicitly apply geometry as well. UpdateLayeredWindow normally
            // does this atomically, but some compositors cache the old bounds.
            SetWindowPos(
                g.overlay,
                HWND_TOPMOST,
                destination.x,
                destination.y,
                size.cx,
                size.cy,
                SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
        }
    }

    if (memoryDc != nullptr) {
        DeleteDC(memoryDc);
    }
    if (bitmap != nullptr) {
        DeleteObject(bitmap);
    }
    ReleaseDC(nullptr, screenDc);
}

void InvalidatePreview() {
    if (g.preview != nullptr && IsWindow(g.preview)) {
        InvalidateRect(g.preview, nullptr, TRUE);
    }
}

void UpdateTrayTip();

void ToggleOverlayVisibility() {
    const bool visible = !g.config.visible;
    g.config.visible = visible;
    g.saved.visible = visible;

    if (visible) {
        RefreshOverlay();
    } else if (g.overlay != nullptr) {
        ShowWindow(g.overlay, SW_HIDE);
    }

    UpdateTrayTip();
    appcfg::Save(g.saved);
}

NOTIFYICONDATAW MakeNotifyIconData() {
    NOTIFYICONDATAW data = {};
    data.cbSize = sizeof(data);
    data.hWnd = g.controller;
    data.uID = kTrayIconId;
    return data;
}

bool AddTrayIcon() {
    if (g.trayAdded || g.controller == nullptr) {
        return g.trayAdded;
    }

    NOTIFYICONDATAW data = MakeNotifyIconData();
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    data.uCallbackMessage = kTrayMessage;
    data.hIcon = g.appIconSmall != nullptr ? g.appIconSmall : g.appIconLarge;
    lstrcpynW(
        data.szTip,
        g.config.visible
            ? L"准星助手 · 已显示 · 右键打开菜单"
            : L"准星助手 · 已隐藏 · 右键打开菜单",
        static_cast<int>(std::size(data.szTip)));

    if (Shell_NotifyIconW(NIM_ADD, &data)) {
        g.trayAdded = true;
        return true;
    }
    return false;
}

void RemoveTrayIcon() {
    if (!g.trayAdded) {
        return;
    }
    NOTIFYICONDATAW data = MakeNotifyIconData();
    Shell_NotifyIconW(NIM_DELETE, &data);
    g.trayAdded = false;
}

void UpdateTrayTip() {
    if (!g.trayAdded) {
        AddTrayIcon();
        return;
    }

    NOTIFYICONDATAW data = MakeNotifyIconData();
    data.uFlags = NIF_TIP | NIF_SHOWTIP;
    lstrcpynW(
        data.szTip,
        g.config.visible
            ? L"准星助手 · 已显示 · 右键打开菜单"
            : L"准星助手 · 已隐藏 · 右键打开菜单",
        static_cast<int>(std::size(data.szTip)));
    Shell_NotifyIconW(NIM_MODIFY, &data);
}

HWND CreateChild(
    const wchar_t* className,
    const wchar_t* text,
    DWORD style,
    int id,
    int x,
    int y,
    int width,
    int height,
    HFONT font = nullptr) {
    HWND control = CreateWindowExW(
        0,
        className,
        text,
        WS_CHILD | WS_VISIBLE | style,
        Scale(x),
        Scale(y),
        Scale(width),
        Scale(height),
        g.settings,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
        g.instance,
        nullptr);
    if (control != nullptr) {
        SendMessageW(
            control,
            WM_SETFONT,
            reinterpret_cast<WPARAM>(font != nullptr ? font : (g.uiFont != nullptr ? g.uiFont : GetStockObject(DEFAULT_GUI_FONT))),
            TRUE);
    }
    return control;
}

void PopulateMonitorCombo() {
    HWND combo = GetDlgItem(g.settings, IDC_CH_MONITOR);
    if (combo == nullptr) {
        return;
    }

    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    if (g.monitors.empty()) {
        SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"（未检测到显示器）"));
        SendMessageW(combo, CB_SETCURSEL, 0, 0);
        EnableWindow(combo, FALSE);
        return;
    }

    EnableWindow(combo, TRUE);
    int selected = -1;
    int primary = 0;
    for (int i = 0; i < static_cast<int>(g.monitors.size()); ++i) {
        const int item = static_cast<int>(
            SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(g.monitors[i].label.c_str())));
        if (item >= 0) {
            SendMessageW(combo, CB_SETITEMDATA, item, static_cast<LPARAM>(i));
        }
        if (!g.config.monitorDevice.empty() && g.monitors[i].device == g.config.monitorDevice) {
            selected = i;
        }
        if (g.monitors[i].primary) {
            primary = i;
        }
    }

    if (selected < 0) {
        selected = primary;
    }
    SendMessageW(combo, CB_SETCURSEL, selected, 0);
}

void UpdateValueLabels() {
    if (g.settings == nullptr) {
        return;
    }

    const std::wstring size = std::to_wstring(g.config.size) + L" px";
    const std::wstring thickness = std::to_wstring(g.config.thickness) + L" px";
    const std::wstring gap = std::to_wstring(g.config.gap) + L" %";
    const std::wstring opacity = std::to_wstring(g.config.opacity) + L" %";

    SetDlgItemTextW(g.settings, IDC_CH_SIZE_VAL, size.c_str());
    SetDlgItemTextW(g.settings, IDC_CH_THICKNESS_VAL, thickness.c_str());
    SetDlgItemTextW(g.settings, IDC_CH_GAP_VAL, gap.c_str());
    SetDlgItemTextW(g.settings, IDC_CH_OPACITY_VAL, opacity.c_str());
    InvalidateRect(GetDlgItem(g.settings, IDC_CH_COLOR), nullptr, TRUE);
    InvalidateRect(GetDlgItem(g.settings, IDC_CH_OUTLINE_COLOR), nullptr, TRUE);
}

void UpdateControlAvailability() {
    if (g.settings == nullptr) {
        return;
    }

    const bool hasThickness = g.config.shape != ch::Shape::Dot;
    const bool hasGap =
        g.config.shape == ch::Shape::Cross ||
        g.config.shape == ch::Shape::CrossDot ||
        g.config.shape == ch::Shape::XShape;

    EnableWindow(GetDlgItem(g.settings, IDC_CH_THICKNESS), hasThickness);
    EnableWindow(GetDlgItem(g.settings, IDC_CH_THICKNESS_VAL), hasThickness);
    EnableWindow(GetDlgItem(g.settings, IDC_CH_GAP), hasGap);
    EnableWindow(GetDlgItem(g.settings, IDC_CH_GAP_VAL), hasGap);
    EnableWindow(GetDlgItem(g.settings, IDC_CH_OUTLINE_COLOR), g.config.outline);
    EnableWindow(GetDlgItem(g.settings, IDC_CH_OUTLINE), TRUE);
}

void SyncConfigFromControls() {
    if (g.settings == nullptr) {
        return;
    }

    HWND shapeCombo = GetDlgItem(g.settings, IDC_CH_SHAPE);
    const int shapeIndex = static_cast<int>(SendMessageW(shapeCombo, CB_GETCURSEL, 0, 0));
    if (shapeIndex >= 0) {
        const LRESULT shapeData = SendMessageW(shapeCombo, CB_GETITEMDATA, shapeIndex, 0);
        if (shapeData >= 0 && shapeData < static_cast<LRESULT>(ch::Shape::Count)) {
            g.config.shape = static_cast<ch::Shape>(shapeData);
        }
    }

    HWND monitorCombo = GetDlgItem(g.settings, IDC_CH_MONITOR);
    const int monitorIndex = static_cast<int>(SendMessageW(monitorCombo, CB_GETCURSEL, 0, 0));
    if (monitorIndex >= 0) {
        const LRESULT itemData = SendMessageW(monitorCombo, CB_GETITEMDATA, monitorIndex, 0);
        if (itemData >= 0 && itemData < static_cast<LRESULT>(g.monitors.size())) {
            g.config.monitorDevice = g.monitors[static_cast<std::size_t>(itemData)].device;
        }
    }

    g.config.size = static_cast<int>(SendMessageW(GetDlgItem(g.settings, IDC_CH_SIZE), TBM_GETPOS, 0, 0));
    g.config.thickness = static_cast<int>(SendMessageW(GetDlgItem(g.settings, IDC_CH_THICKNESS), TBM_GETPOS, 0, 0));
    g.config.gap = static_cast<int>(SendMessageW(GetDlgItem(g.settings, IDC_CH_GAP), TBM_GETPOS, 0, 0));
    g.config.opacity = static_cast<int>(SendMessageW(GetDlgItem(g.settings, IDC_CH_OPACITY), TBM_GETPOS, 0, 0));
    g.config.outline = Button_GetCheck(GetDlgItem(g.settings, IDC_CH_OUTLINE)) == BST_CHECKED;
    appcfg::Validate(g.config);
}

void PopulateControlsFromConfig() {
    if (g.settings == nullptr) {
        return;
    }

    g.updatingUi = true;

    HWND shapeCombo = GetDlgItem(g.settings, IDC_CH_SHAPE);
    const int shapeCount = static_cast<int>(SendMessageW(shapeCombo, CB_GETCOUNT, 0, 0));
    for (int i = 0; i < shapeCount; ++i) {
        const LRESULT data = SendMessageW(shapeCombo, CB_GETITEMDATA, i, 0);
        if (data == static_cast<LRESULT>(g.config.shape)) {
            SendMessageW(shapeCombo, CB_SETCURSEL, i, 0);
            break;
        }
    }

    PopulateMonitorCombo();

    SendMessageW(GetDlgItem(g.settings, IDC_CH_SIZE), TBM_SETPOS, TRUE, g.config.size);
    SendMessageW(GetDlgItem(g.settings, IDC_CH_THICKNESS), TBM_SETPOS, TRUE, g.config.thickness);
    SendMessageW(GetDlgItem(g.settings, IDC_CH_GAP), TBM_SETPOS, TRUE, g.config.gap);
    SendMessageW(GetDlgItem(g.settings, IDC_CH_OPACITY), TBM_SETPOS, TRUE, g.config.opacity);
    Button_SetCheck(GetDlgItem(g.settings, IDC_CH_OUTLINE), g.config.outline ? BST_CHECKED : BST_UNCHECKED);

    UpdateValueLabels();
    UpdateControlAvailability();
    InvalidatePreview();
    g.updatingUi = false;
}

void OnSettingsControlChanged() {
    if (g.updatingUi || g.settings == nullptr) {
        return;
    }
    SyncConfigFromControls();
    UpdateValueLabels();
    UpdateControlAvailability();
    RefreshOverlay();
    InvalidatePreview();
}

void RestoreDefaultSettings() {
    const bool visible = g.config.visible;
    const std::wstring monitor = g.config.monitorDevice;
    g.config = appcfg::Defaults();
    g.config.visible = visible;
    g.config.monitorDevice = monitor;
    PopulateControlsFromConfig();
    RefreshOverlay();
}

void ChooseCrosshairColor(bool outlineColor) {
    static COLORREF customColors[16] = {
        RGB(57, 255, 20), RGB(255, 45, 85), RGB(0, 229, 255), RGB(255, 0, 255),
        RGB(255, 235, 59), RGB(255, 255, 255), RGB(0, 0, 0), RGB(255, 128, 0),
        RGB(128, 255, 0), RGB(0, 255, 128), RGB(0, 128, 255), RGB(128, 0, 255),
        RGB(255, 0, 128), RGB(200, 200, 200), RGB(80, 80, 80), RGB(255, 215, 0)
    };

    CHOOSECOLORW choice = {};
    choice.lStructSize = sizeof(choice);
    choice.hwndOwner = g.settings;
    choice.rgbResult = RgbToColorRef(
        static_cast<std::uint32_t>(outlineColor ? g.config.outlineColor : g.config.color));
    choice.lpCustColors = customColors;
    choice.Flags = CC_FULLOPEN | CC_RGBINIT | CC_ANYCOLOR;

    if (!ChooseColorW(&choice)) {
        return;
    }

    const int color = static_cast<int>(ColorRefToRgb(choice.rgbResult));
    if (outlineColor) {
        g.config.outlineColor = color;
    } else {
        g.config.color = color;
    }
    OnSettingsControlChanged();
}

void CommitSettings() {
    if (g.settings == nullptr) {
        return;
    }

    SyncConfigFromControls();
    appcfg::Validate(g.config);
    g.saved = g.config;
    if (!appcfg::Save(g.saved)) {
        MessageBoxW(
            g.settings,
            L"设置无法写入配置目录，但本次运行期间仍会保持当前设置。",
            kAppName,
            MB_OK | MB_ICONWARNING);
    }
    RefreshOverlay();
    ShowWindow(g.settings, SW_HIDE);
}

void CancelSettings() {
    if (g.settings == nullptr) {
        return;
    }

    const bool visible = g.config.visible;
    g.config = g.snapshot;
    g.config.visible = visible;
    PopulateControlsFromConfig();
    RefreshOverlay();
    ShowWindow(g.settings, SW_HIDE);
}

void DrawColorButton(const DRAWITEMSTRUCT* item) {
    if (item == nullptr) {
        return;
    }

    const bool outlineButton = item->CtlID == IDC_CH_OUTLINE_COLOR;
    const std::uint32_t rgb = static_cast<std::uint32_t>(
        outlineButton ? g.config.outlineColor : g.config.color) & 0x00FFFFFFu;
    const bool enabled = (item->itemState & ODS_DISABLED) == 0;
    const bool pressed = (item->itemState & ODS_SELECTED) != 0;

    COLORREF fill = RgbToColorRef(rgb);
    if (!enabled) {
        fill = GetSysColor(COLOR_3DFACE);
    } else if (pressed) {
        fill = RGB(
            std::max(0, static_cast<int>(GetRValue(fill)) - 25),
            std::max(0, static_cast<int>(GetGValue(fill)) - 25),
            std::max(0, static_cast<int>(GetBValue(fill)) - 25));
    }

    FillRectColor(item->hDC, item->rcItem, GetSysColor(COLOR_WINDOW));

    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(
        PS_SOLID,
        1,
        enabled ? RGB(110, 110, 110) : GetSysColor(COLOR_3DSHADOW));
    if (brush == nullptr || pen == nullptr) {
        if (brush != nullptr) {
            DeleteObject(brush);
        }
        if (pen != nullptr) {
            DeleteObject(pen);
        }
        return;
    }

    HGDIOBJ oldBrush = SelectObject(item->hDC, brush);
    HGDIOBJ oldPen = SelectObject(item->hDC, pen);
    RECT rect = item->rcItem;
    RoundRect(item->hDC, rect.left, rect.top, rect.right, rect.bottom, Scale(8), Scale(8));
    SelectObject(item->hDC, oldPen);
    SelectObject(item->hDC, oldBrush);
    DeleteObject(pen);
    DeleteObject(brush);

    const std::wstring label =
        (outlineButton ? L"描边色  " : L"准星色  ") + HexColor(rgb);

    SetBkMode(item->hDC, TRANSPARENT);
    if (enabled) {
        SetTextColor(item->hDC, IsDarkColor(rgb) ? RGB(255, 255, 255) : RGB(16, 18, 20));
    } else {
        SetTextColor(item->hDC, GetSysColor(COLOR_GRAYTEXT));
    }

    HFONT oldFont = static_cast<HFONT>(
        SelectObject(item->hDC, g.uiFont != nullptr ? g.uiFont : GetStockObject(DEFAULT_GUI_FONT)));
    DrawTextW(
        item->hDC,
        label.c_str(),
        -1,
        &rect,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(item->hDC, oldFont);

    if ((item->itemState & ODS_FOCUS) != 0) {
        RECT focus = item->rcItem;
        InflateRect(&focus, -Scale(3), -Scale(3));
        DrawFocusRect(item->hDC, &focus);
    }
}

void DrawPreview(HDC dc, const RECT& client) {
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) {
        return;
    }

    const int middle = width / 2;
    const RECT leftRect = { 0, 0, middle, height };
    const RECT rightRect = { middle, 0, width, height };
    FillRectColor(dc, leftRect, RGB(21, 25, 31));
    FillRectColor(dc, rightRect, RGB(228, 232, 238));

    const int grid = std::max(8, Scale(24));
    HPEN darkPen = CreatePen(PS_SOLID, 1, RGB(36, 42, 52));
    HPEN lightPen = CreatePen(PS_SOLID, 1, RGB(205, 210, 217));
    if (darkPen != nullptr && lightPen != nullptr) {
        HGDIOBJ oldPen = SelectObject(dc, darkPen);
        for (int x = 0; x < middle; x += grid) {
            MoveToEx(dc, x, 0, nullptr);
            LineTo(dc, x, height);
        }
        for (int y = 0; y < height; y += grid) {
            MoveToEx(dc, 0, y, nullptr);
            LineTo(dc, middle, y);
        }

        SelectObject(dc, lightPen);
        for (int x = middle; x < width; x += grid) {
            MoveToEx(dc, x, 0, nullptr);
            LineTo(dc, x, height);
        }
        for (int y = 0; y < height; y += grid) {
            MoveToEx(dc, middle, y, nullptr);
            LineTo(dc, width, y);
        }
        SelectObject(dc, oldPen);
    }
    if (darkPen != nullptr) {
        DeleteObject(darkPen);
    }
    if (lightPen != nullptr) {
        DeleteObject(lightPen);
    }

    SetBkMode(dc, TRANSPARENT);
    HFONT oldFont = static_cast<HFONT>(
        SelectObject(dc, g.smallFont != nullptr ? g.smallFont : GetStockObject(DEFAULT_GUI_FONT)));

    RECT leftLabel = { Scale(10), Scale(7), middle - Scale(8), Scale(24) };
    SetTextColor(dc, RGB(130, 141, 156));
    DrawTextW(dc, L"深色背景", -1, &leftLabel, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);

    RECT rightLabel = { middle + Scale(8), Scale(7), width - Scale(10), Scale(24) };
    SetTextColor(dc, RGB(92, 101, 113));
    DrawTextW(dc, L"浅色背景", -1, &rightLabel, DT_RIGHT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);

    ch::RenderParams params = MakeRenderParams();
    const int availableHalf = std::max(8, (std::min(width, height) - Scale(38)) / 2);
    const float neededHalf = static_cast<float>(params.size) +
                             static_cast<float>(params.thickness) * 0.5f + 4.0f;
    // Show small crosshairs enlarged so shape, outline and color remain easy to judge.
    const float previewZoom = 2.4f * static_cast<float>(g.dpi) / 96.0f;
    const float factor = std::min(
        previewZoom,
        static_cast<float>(availableHalf) / std::max(1.0f, neededHalf));
    params.size = std::max(2, static_cast<int>(std::lround(static_cast<float>(params.size) * factor)));
    params.thickness = std::max(1, static_cast<int>(std::lround(static_cast<float>(params.thickness) * factor)));

    const ch::Image image = ch::Render(params);
    const int imageX = (width - image.width) / 2;
    const int imageY = (height - image.height) / 2;
    DrawImageWithAlpha(dc, imageX, imageY, image);

    SelectObject(dc, oldFont);

    HBRUSH border = CreateSolidBrush(RGB(176, 181, 189));
    if (border != nullptr) {
        FrameRect(dc, &client, border);
        DeleteObject(border);
    }
}

void CreateSettingsWindow() {
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    const DWORD exStyle = WS_EX_CONTROLPARENT | WS_EX_APPWINDOW;

    RECT windowRect = { 0, 0, Scale(kBaseClientWidth), Scale(kBaseClientHeight) };
    using AdjustWindowRectExForDpiFn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
    const auto adjustForDpi = reinterpret_cast<AdjustWindowRectExForDpiFn>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "AdjustWindowRectExForDpi"));
    if (adjustForDpi != nullptr) {
        adjustForDpi(&windowRect, style, FALSE, exStyle, static_cast<UINT>(g.dpi));
    } else {
        AdjustWindowRectEx(&windowRect, style, FALSE, exStyle);
    }
    const int windowWidth = windowRect.right - windowRect.left;
    const int windowHeight = windowRect.bottom - windowRect.top;

    RECT workArea = {};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    const int workWidth = static_cast<int>(workArea.right - workArea.left);
    const int workHeight = static_cast<int>(workArea.bottom - workArea.top);
    const int x = static_cast<int>(workArea.left) + std::max(0, (workWidth - windowWidth) / 2);
    const int y = static_cast<int>(workArea.top) + std::max(0, (workHeight - windowHeight) / 2);

    g.settings = CreateWindowExW(
        exStyle,
        kSettingsClass,
        L"准星助手 - 设置",
        style,
        x,
        y,
        windowWidth,
        windowHeight,
        nullptr,
        nullptr,
        g.instance,
        nullptr);
    if (g.settings == nullptr) {
        return;
    }

    g.preview = CreateWindowExW(
        0,
        kPreviewClass,
        L"",
        WS_CHILD | WS_VISIBLE,
        Scale(24),
        Scale(20),
        Scale(512),
        Scale(130),
        g.settings,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CH_PREVIEW)),
        g.instance,
        nullptr);

    HWND shapeCombo = CreateChild(
        WC_COMBOBOXW,
        L"",
        CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
        IDC_CH_SHAPE,
        96,
        164,
        180,
        220);
    for (int i = 0; i < static_cast<int>(ch::Shape::Count); ++i) {
        const int item = static_cast<int>(SendMessageW(
            shapeCombo,
            CB_ADDSTRING,
            0,
            reinterpret_cast<LPARAM>(ch::ShapeName(static_cast<ch::Shape>(i)))));
        if (item >= 0) {
            SendMessageW(shapeCombo, CB_SETITEMDATA, item, static_cast<LPARAM>(i));
        }
    }

    CreateChild(
        WC_COMBOBOXW,
        L"",
        CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
        IDC_CH_MONITOR,
        344,
        164,
        192,
        220);

    CreateChild(L"STATIC", L"形状", SS_LEFT, 0, 24, 170, 64, 22);
    CreateChild(L"STATIC", L"显示器", SS_LEFT, 0, 288, 170, 52, 22);

    CreateChild(L"STATIC", L"大小", SS_LEFT, 0, 24, 208, 64, 22);
    CreateChild(
        TRACKBAR_CLASSW,
        L"",
        TBS_HORZ | TBS_NOTICKS | WS_TABSTOP,
        IDC_CH_SIZE,
        96,
        202,
        300,
        32);
    CreateChild(L"STATIC", L"", SS_RIGHT, IDC_CH_SIZE_VAL, 404, 208, 132, 22);
    SendMessageW(GetDlgItem(g.settings, IDC_CH_SIZE), TBM_SETRANGE, TRUE, MAKELPARAM(4, 80));
    SendMessageW(GetDlgItem(g.settings, IDC_CH_SIZE), TBM_SETPAGESIZE, 0, 2);

    CreateChild(L"STATIC", L"粗细", SS_LEFT, 0, 24, 248, 64, 22);
    CreateChild(
        TRACKBAR_CLASSW,
        L"",
        TBS_HORZ | TBS_NOTICKS | WS_TABSTOP,
        IDC_CH_THICKNESS,
        96,
        242,
        300,
        32);
    CreateChild(L"STATIC", L"", SS_RIGHT, IDC_CH_THICKNESS_VAL, 404, 248, 132, 22);
    SendMessageW(GetDlgItem(g.settings, IDC_CH_THICKNESS), TBM_SETRANGE, TRUE, MAKELPARAM(1, 12));
    SendMessageW(GetDlgItem(g.settings, IDC_CH_THICKNESS), TBM_SETPAGESIZE, 0, 1);

    CreateChild(L"STATIC", L"中心间隙", SS_LEFT, 0, 24, 288, 64, 22);
    CreateChild(
        TRACKBAR_CLASSW,
        L"",
        TBS_HORZ | TBS_NOTICKS | WS_TABSTOP,
        IDC_CH_GAP,
        96,
        282,
        300,
        32);
    CreateChild(L"STATIC", L"", SS_RIGHT, IDC_CH_GAP_VAL, 404, 288, 132, 22);
    SendMessageW(GetDlgItem(g.settings, IDC_CH_GAP), TBM_SETRANGE, TRUE, MAKELPARAM(0, 80));
    SendMessageW(GetDlgItem(g.settings, IDC_CH_GAP), TBM_SETPAGESIZE, 0, 5);

    CreateChild(L"STATIC", L"不透明度", SS_LEFT, 0, 24, 328, 64, 22);
    CreateChild(
        TRACKBAR_CLASSW,
        L"",
        TBS_HORZ | TBS_NOTICKS | WS_TABSTOP,
        IDC_CH_OPACITY,
        96,
        322,
        300,
        32);
    CreateChild(L"STATIC", L"", SS_RIGHT, IDC_CH_OPACITY_VAL, 404, 328, 132, 22);
    SendMessageW(GetDlgItem(g.settings, IDC_CH_OPACITY), TBM_SETRANGE, TRUE, MAKELPARAM(10, 100));
    SendMessageW(GetDlgItem(g.settings, IDC_CH_OPACITY), TBM_SETPAGESIZE, 0, 5);

    CreateChild(L"STATIC", L"准星颜色", SS_LEFT, 0, 24, 370, 64, 22);
    CreateChild(
        L"BUTTON",
        L"",
        BS_OWNERDRAW | WS_TABSTOP,
        IDC_CH_COLOR,
        96,
        364,
        150,
        32);
    CreateChild(
        L"BUTTON",
        L"启用描边",
        BS_AUTOCHECKBOX | WS_TABSTOP,
        IDC_CH_OUTLINE,
        258,
        368,
        80,
        26);
    CreateChild(
        L"BUTTON",
        L"",
        BS_OWNERDRAW | WS_TABSTOP,
        IDC_CH_OUTLINE_COLOR,
        344,
        364,
        192,
        32);

    CreateChild(L"STATIC", L"", SS_ETCHEDHORZ, 0, 24, 404, 512, 2);

    CreateChild(
        L"STATIC",
        L"提示：游戏请使用“无边框窗口”或“窗口化全屏”模式；独占全屏会遮住所有桌面叠加层。\n"
        L"预览会按比例放大以便观察；不透明度 100% 表示完全不透明。",
        SS_LEFT,
        IDC_CH_NOTE,
        24,
        412,
        512,
        42,
        g.smallFont);

    CreateChild(
        L"BUTTON",
        L"恢复默认",
        BS_PUSHBUTTON | WS_TABSTOP,
        IDC_CH_RESTORE,
        24,
        480,
        150,
        36);
    CreateChild(
        L"BUTTON",
        L"确定",
        BS_DEFPUSHBUTTON | WS_TABSTOP,
        IDOK,
        326,
        480,
        100,
        36);
    CreateChild(
        L"BUTTON",
        L"取消",
        BS_PUSHBUTTON | WS_TABSTOP,
        IDCANCEL,
        436,
        480,
        100,
        36);

    PopulateControlsFromConfig();
}

void OpenSettings() {
    if (g.settings != nullptr && IsWindowVisible(g.settings)) {
        if (IsIconic(g.settings)) {
            ShowWindow(g.settings, SW_RESTORE);
        }
        SetForegroundWindow(g.settings);
        return;
    }

    g.snapshot = g.config;
    RefreshMonitors();

    if (g.settings == nullptr) {
        CreateSettingsWindow();
        if (g.settings == nullptr) {
            MessageBoxW(
                g.controller,
                L"无法创建设置窗口。",
                kAppName,
                MB_OK | MB_ICONERROR);
            return;
        }
    } else {
        PopulateControlsFromConfig();
    }

    ShowWindow(g.settings, SW_RESTORE);
    SetForegroundWindow(g.settings);
    SetFocus(GetDlgItem(g.settings, IDC_CH_SHAPE));
}

void ExitApplication() {
    if (g.exiting) {
        return;
    }
    g.exiting = true;

    appcfg::Save(g.saved);
    RemoveTrayIcon();

    if (g.settings != nullptr && IsWindow(g.settings)) {
        DestroyWindow(g.settings);
    }
    if (g.overlay != nullptr && IsWindow(g.overlay)) {
        DestroyWindow(g.overlay);
    }
    if (g.controller != nullptr && IsWindow(g.controller)) {
        DestroyWindow(g.controller);
    }
}

void HandleAppCommand(UINT command) {
    switch (command) {
    case IDM_SETTINGS:
        OpenSettings();
        break;
    case IDM_TOGGLE:
        ToggleOverlayVisibility();
        break;
    case IDM_EXIT:
        ExitApplication();
        break;
    default:
        break;
    }
}

void ShowTrayMenu() {
    HMENU menu = CreatePopupMenu();
    if (menu == nullptr) {
        return;
    }

    AppendMenuW(menu, MF_STRING, IDM_SETTINGS, L"设置(&S)...");
    AppendMenuW(
        menu,
        MF_STRING | (g.config.visible ? MF_CHECKED : MF_UNCHECKED),
        IDM_TOGGLE,
        L"显示准星(&V)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_EXIT, L"退出(&X)");
    SetMenuDefaultItem(menu, IDM_SETTINGS, FALSE);

    POINT cursor = {};
    GetCursorPos(&cursor);
    HWND owner = (g.settings != nullptr && IsWindowVisible(g.settings))
                     ? g.settings
                     : g.controller;
    SetForegroundWindow(owner);
    const UINT command = static_cast<UINT>(TrackPopupMenu(
        menu,
        TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
        cursor.x,
        cursor.y,
        0,
        owner,
        nullptr));
    PostMessageW(owner, WM_NULL, 0, 0);
    DestroyMenu(menu);

    if (command != 0) {
        HandleAppCommand(command);
    }
}

LRESULT CALLBACK ControllerWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_ERASEBKGND:
        return 1;
    case WM_DESTROY:
        g.overlay = nullptr;
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

LRESULT CALLBACK PreviewWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT paint = {};
        HDC dc = BeginPaint(hwnd, &paint);
        RECT client = {};
        GetClientRect(hwnd, &client);
        const int width = client.right - client.left;
        const int height = client.bottom - client.top;
        if (width > 0 && height > 0) {
            HDC memoryDc = CreateCompatibleDC(dc);
            HBITMAP bitmap = CreateCompatibleBitmap(dc, width, height);
            if (memoryDc != nullptr && bitmap != nullptr) {
                HGDIOBJ oldBitmap = SelectObject(memoryDc, bitmap);
                DrawPreview(memoryDc, client);
                BitBlt(dc, 0, 0, width, height, memoryDc, 0, 0, SRCCOPY);
                SelectObject(memoryDc, oldBitmap);
            }
            if (bitmap != nullptr) {
                DeleteObject(bitmap);
            }
            if (memoryDc != nullptr) {
                DeleteDC(memoryDc);
            }
        }
        EndPaint(hwnd, &paint);
        return 0;
    }
    case WM_DESTROY:
        if (g.preview == hwnd) {
            g.preview = nullptr;
        }
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

LRESULT CALLBACK SettingsWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_COMMAND: {
        const int controlId = LOWORD(wParam);
        const int notification = HIWORD(wParam);
        switch (controlId) {
        case IDOK:
            if (notification == BN_CLICKED) {
                CommitSettings();
            }
            return 0;
        case IDCANCEL:
            if (notification == BN_CLICKED) {
                CancelSettings();
            }
            return 0;
        case IDC_CH_RESTORE:
            if (notification == BN_CLICKED) {
                RestoreDefaultSettings();
            }
            return 0;
        case IDC_CH_COLOR:
            if (notification == BN_CLICKED) {
                ChooseCrosshairColor(false);
            }
            return 0;
        case IDC_CH_OUTLINE_COLOR:
            if (notification == BN_CLICKED) {
                ChooseCrosshairColor(true);
            }
            return 0;
        case IDC_CH_OUTLINE:
            if (notification == BN_CLICKED) {
                OnSettingsControlChanged();
            }
            return 0;
        case IDC_CH_SHAPE:
        case IDC_CH_MONITOR:
            if (notification == CBN_SELCHANGE) {
                OnSettingsControlChanged();
            }
            return 0;
        default:
            break;
        }
        break;
    }
    case WM_HSCROLL: {
        HWND control = reinterpret_cast<HWND>(lParam);
        if (control == GetDlgItem(hwnd, IDC_CH_SIZE) ||
            control == GetDlgItem(hwnd, IDC_CH_THICKNESS) ||
            control == GetDlgItem(hwnd, IDC_CH_GAP) ||
            control == GetDlgItem(hwnd, IDC_CH_OPACITY)) {
            OnSettingsControlChanged();
        }
        return 0;
    }
    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT* item = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        if (item != nullptr &&
            (item->CtlID == IDC_CH_COLOR || item->CtlID == IDC_CH_OUTLINE_COLOR)) {
            DrawColorButton(item);
            return TRUE;
        }
        break;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        HWND control = reinterpret_cast<HWND>(lParam);
        SetBkMode(dc, TRANSPARENT);
        const int controlId = GetDlgCtrlID(control);
        if (controlId == IDC_CH_NOTE) {
            SetTextColor(dc, RGB(102, 108, 118));
        } else if (!IsWindowEnabled(control)) {
            SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
        } else {
            SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
        }
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
    }
    case WM_CLOSE:
        CancelSettings();
        return 0;
    case WM_DESTROY:
        g.settings = nullptr;
        g.preview = nullptr;
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT CALLBACK ControllerWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (g.taskbarCreated != 0 && message == g.taskbarCreated) {
        g.trayAdded = false;
        AddTrayIcon();
        return 0;
    }

    switch (message) {
    case WM_COMMAND:
        HandleAppCommand(static_cast<UINT>(LOWORD(wParam)));
        return 0;

    case WM_TIMER:
        if (wParam == kTopmostTimerId) {
            EnsureTopmost();
            return 0;
        }
        break;

    case WM_DISPLAYCHANGE:
        RefreshMonitors();
        if (g.settings != nullptr && IsWindowVisible(g.settings)) {
            HWND monitorCombo = GetDlgItem(g.settings, IDC_CH_MONITOR);
            if (monitorCombo != nullptr) {
                g.updatingUi = true;
                PopulateMonitorCombo();
                g.updatingUi = false;
            }
        }
        RefreshOverlay();
        return 0;

    case WM_SETTINGCHANGE:
        if (wParam == SPI_SETWORKAREA) {
            EnsureTopmost();
        }
        break;

    case kTrayMessage:
        switch (LOWORD(lParam)) {
        case WM_RBUTTONUP:
        case WM_CONTEXTMENU:
            ShowTrayMenu();
            return 0;
        case WM_LBUTTONDBLCLK:
            OpenSettings();
            return 0;
        default:
            break;
        }
        break;

    case kOpenSettingsMessage:
        OpenSettings();
        return 0;

    case WM_QUERYENDSESSION:
        return TRUE;

    case WM_ENDSESSION:
        if (wParam != 0) {
            appcfg::Save(g.saved);
            RemoveTrayIcon();
        }
        return 0;

    case WM_CLOSE:
        ExitApplication();
        return 0;

    case WM_DESTROY:
        if (g.topmostTimer != 0) {
            KillTimer(hwnd, kTopmostTimerId);
            g.topmostTimer = 0;
        }
        g.controller = nullptr;
        PostQuitMessage(0);
        return 0;

    default:
        break;
    }

    return DefWindowProcW(hwnd, message, wParam, lParam);
}

bool RegisterWindowClasses() {
    WNDCLASSEXW controller = {};
    controller.cbSize = sizeof(controller);
    controller.hInstance = g.instance;
    controller.lpfnWndProc = ControllerWndProc;
    controller.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    controller.hIcon = g.appIconLarge;
    controller.hIconSm = g.appIconSmall;
    controller.lpszClassName = kControllerClass;
    if (!RegisterClassExW(&controller)) {
        return false;
    }

    WNDCLASSEXW overlay = {};
    overlay.cbSize = sizeof(overlay);
    overlay.hInstance = g.instance;
    overlay.lpfnWndProc = OverlayWndProc;
    overlay.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    overlay.lpszClassName = kOverlayClass;
    if (!RegisterClassExW(&overlay)) {
        return false;
    }

    WNDCLASSEXW preview = {};
    preview.cbSize = sizeof(preview);
    preview.hInstance = g.instance;
    preview.lpfnWndProc = PreviewWndProc;
    preview.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    preview.style = CS_HREDRAW | CS_VREDRAW;
    preview.lpszClassName = kPreviewClass;
    if (!RegisterClassExW(&preview)) {
        return false;
    }

    WNDCLASSEXW settings = {};
    settings.cbSize = sizeof(settings);
    settings.hInstance = g.instance;
    settings.lpfnWndProc = SettingsWndProc;
    settings.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    settings.hIcon = g.appIconLarge;
    settings.hIconSm = g.appIconSmall;
    settings.style = CS_HREDRAW | CS_VREDRAW;
    settings.hbrBackground = reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(COLOR_WINDOW + 1));
    settings.lpszClassName = kSettingsClass;
    if (!RegisterClassExW(&settings)) {
        return false;
    }

    return true;
}

void CleanupResources() {
    if (g.settings != nullptr && IsWindow(g.settings)) {
        DestroyWindow(g.settings);
        g.settings = nullptr;
    }
    if (g.overlay != nullptr && IsWindow(g.overlay)) {
        DestroyWindow(g.overlay);
        g.overlay = nullptr;
    }
    if (g.controller != nullptr && IsWindow(g.controller)) {
        DestroyWindow(g.controller);
        g.controller = nullptr;
    }
    if (g.uiFont != nullptr) {
        DeleteObject(g.uiFont);
        g.uiFont = nullptr;
    }
    if (g.smallFont != nullptr) {
        DeleteObject(g.smallFont);
        g.smallFont = nullptr;
    }
    if (g.appIconLarge != nullptr) {
        DestroyIcon(g.appIconLarge);
        g.appIconLarge = nullptr;
    }
    if (g.appIconSmall != nullptr) {
        DestroyIcon(g.appIconSmall);
        g.appIconSmall = nullptr;
    }
}

bool IsSettingsMessage(const MSG& message) {
    return g.settings != nullptr && IsWindowVisible(g.settings) &&
           (message.hwnd == g.settings || IsChild(g.settings, message.hwnd));
}

bool HandleSettingsKeyboard(MSG& message) {
    if (message.message != WM_KEYDOWN) {
        return false;
    }

    HWND focus = GetFocus();
    wchar_t className[64] = {};
    if (focus != nullptr) {
        GetClassNameW(focus, className, static_cast<int>(std::size(className)));
    }
    const bool combo = lstrcmpiW(className, L"ComboBox") == 0;
    const bool comboDropped =
        combo && SendMessageW(focus, CB_GETDROPPEDSTATE, 0, 0) != 0;

    if (message.wParam == VK_ESCAPE && !comboDropped) {
        CancelSettings();
        return true;
    }

    if (message.wParam == VK_RETURN && !comboDropped) {
        if (lstrcmpiW(className, L"Button") == 0 && focus != nullptr) {
            SendMessageW(focus, BM_CLICK, 0, 0);
        } else {
            CommitSettings();
        }
        return true;
    }

    return false;
}

} // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int) {
    g.instance = instance;
    SetProcessDPIAware();

    HDC screenDc = GetDC(nullptr);
    if (screenDc != nullptr) {
        g.dpi = GetDeviceCaps(screenDc, LOGPIXELSX);
        ReleaseDC(nullptr, screenDc);
    }
    if (g.dpi < 96) {
        g.dpi = 96;
    }

    INITCOMMONCONTROLSEX commonControls = {};
    commonControls.dwSize = sizeof(commonControls);
    commonControls.dwICC = ICC_BAR_CLASSES | ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES;
    InitCommonControlsEx(&commonControls);

    g.taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    HANDLE mutex = CreateMutexW(nullptr, TRUE, kMutexName);
    if (mutex == nullptr) {
        MessageBoxW(nullptr, L"无法初始化准星助手。", kAppName, MB_OK | MB_ICONERROR);
        return 1;
    }

    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        for (int attempt = 0; attempt < 20; ++attempt) {
            HWND existing = FindWindowW(kControllerClass, nullptr);
            if (existing != nullptr) {
                PostMessageW(existing, kOpenSettingsMessage, 0, 0);
                break;
            }
            Sleep(50);
        }
        CloseHandle(mutex);
        return 0;
    }

    g.saved = appcfg::Load();
    g.config = g.saved;
    CreateFonts();

    g.appIconLarge = static_cast<HICON>(LoadImageW(
        instance,
        MAKEINTRESOURCEW(IDI_APP),
        IMAGE_ICON,
        GetSystemMetrics(SM_CXICON),
        GetSystemMetrics(SM_CYICON),
        LR_DEFAULTCOLOR));
    g.appIconSmall = static_cast<HICON>(LoadImageW(
        instance,
        MAKEINTRESOURCEW(IDI_APP),
        IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),
        GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR));

    if (!RegisterWindowClasses()) {
        MessageBoxW(nullptr, L"无法注册窗口类。", kAppName, MB_OK | MB_ICONERROR);
        CleanupResources();
        CloseHandle(mutex);
        return 1;
    }

    g.controller = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        kControllerClass,
        kAppName,
        WS_POPUP,
        0,
        0,
        0,
        0,
        nullptr,
        nullptr,
        instance,
        nullptr);
    if (g.controller == nullptr) {
        MessageBoxW(nullptr, L"无法创建主窗口。", kAppName, MB_OK | MB_ICONERROR);
        CleanupResources();
        CloseHandle(mutex);
        return 1;
    }

    RefreshMonitors();

    g.overlay = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW |
            WS_EX_TOPMOST | WS_EX_NOACTIVATE,
        kOverlayClass,
        L"",
        WS_POPUP,
        0,
        0,
        1,
        1,
        nullptr,
        nullptr,
        instance,
        nullptr);
    if (g.overlay == nullptr) {
        MessageBoxW(nullptr, L"无法创建准星覆盖层。", kAppName, MB_OK | MB_ICONERROR);
        CleanupResources();
        CloseHandle(mutex);
        return 1;
    }

    RefreshOverlay();
    AddTrayIcon();
    g.topmostTimer = SetTimer(g.controller, kTopmostTimerId, kTopmostIntervalMs, nullptr);

    MSG message = {};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (IsSettingsMessage(message) && HandleSettingsKeyboard(message)) {
            continue;
        }
        if (IsSettingsMessage(message) && IsDialogMessageW(g.settings, &message)) {
            continue;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    appcfg::Save(g.saved);
    RemoveTrayIcon();
    CleanupResources();
    CloseHandle(mutex);
    return static_cast<int>(message.wParam);
}
