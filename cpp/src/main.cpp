#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>

#include <filesystem>
#include <string>
#include <vector>
#include <fstream>
#include <vector>

#include "pack_core.hpp"
#include "runtime_assets.hpp"

#define IDD_MAIN 100

enum : int {
    IDC_TOP=4100, IDC_TIPS=4101, IDC_REGISTER=4102, IDC_SOURCE=4107, IDC_SOURCE_DIR=4108,
    IDC_SAVE=4110, IDC_STARTUP=4111, IDC_SAVE_FILE=4112, IDC_KERNEL=4114, IDC_PARAMS=4116,
    IDC_COMPAT=4118, IDC_PACKER=4120, IDC_BITS=4122, IDC_METHOD=4124, IDC_LEVEL=4126,
    IDC_RUN=4127, IDC_X86=4129, IDC_X86_FILE=4130, IDC_X64=4132, IDC_X64_FILE=4133,
    IDC_BOOT=4134, IDC_HIDE_RUN=4135, IDC_ADMIN=4136, IDC_COMPAT_ALG=4137, IDC_EXTRACT_PATH=4138,
    IDC_APPEND=4140, IDC_PROGRESS=4141, IDC_SHORTCUT=4142, IDC_DELETE_RELEASE=4143,
    IDC_SELF_DELETE=4144, IDC_EXCLUDE=4145, IDC_NOWAIT=4146, IDC_MULTI=4147, IDC_HIDE_DIR=4148,
    IDC_HIDE_FILE=4149, IDC_READONLY=4150, IDC_DELETE_TARGET=4151, IDC_OVERWRITE=4152,
    IDC_OPEN_DIR=4153, IDC_VARIABLE=4154, IDC_PROTECT=4155, IDC_WAIT_CHILD=4156, IDC_PASSWORD=4157,
    IDC_AUTO_PASSWORD=4158, IDC_ARCHIVE_PASSWORD=4159, IDC_NO_EXTRACT=4160, IDC_SPLASH_EDIT=4162,
    IDC_SPLASH_FILE=4163, IDC_SPLASH=4164, IDC_URL_EDIT=4166, IDC_TEXT_EDIT=4168, IDC_ICON_FILE=4169,
    IDC_ICON_COMBO=4170, IDC_ICON_IMPORT=4171, IDC_VERSION=4172, IDC_VERSION_COMBO=4173,
    IDC_VERSION_EDIT=4174, IDC_VERSION_IMPORT=4175, IDC_SAVE_DATA=4187, IDC_AUTO_MAKE=4188,
    IDC_VERSION_FLAG=4189, IDC_PROGRESS_BAR=4190, IDC_EXIT_AFTER=4191, IDC_OPEN_AFTER=4192,
    IDC_ABOUT=4193, IDC_BACKGROUND=4096, IDC_MANAGE=4099, IDC_BUILD=4098, IDC_EXIT=4097,
    IDC_ADVANCED=4196, IDC_ADVANCED_PANEL=4197, IDC_ADVANCED_TITLE=4198,
};

namespace {
HWND g_dlg = nullptr;
HFONT g_font = nullptr;
HWND g_manage = nullptr;
bool g_advanced_open = false;

enum : int {
    MID_SINGLE_PATH=5001, MID_SINGLE_PICK=5002, MID_ARCHIVE_PATH=5003, MID_ARCHIVE_PICK=5004,
    MID_CONFIG_PATH=5005, MID_CONFIG_PICK=5006, MID_SFX_PATH=5007, MID_SFX_PICK=5008,
    MID_PASSWORD_EDIT=5009, MID_PACKER=5010, MID_X86=5011, MID_X64=5012, MID_EXTRACT=5013,
    MID_MODIFY=5014, MID_SCRIPT=5015, MID_START=5016, MID_CLOSE=5017,
};

HWND add_control(HWND parent, const wchar_t* klass, const wchar_t* text, DWORD style,
                 int x, int y, int w, int h, int id, DWORD ex = 0) {
    HWND control = CreateWindowExW(ex, klass, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h,
                                   parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    if (g_font && control) SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
    return control;
}
HWND add_static(HWND p, const wchar_t* t, int x, int y, int w, int h, int id) { return add_control(p,L"STATIC",t,SS_LEFT,x,y,w,h,id); }
HWND add_edit(HWND p, int x, int y, int w, int h, int id) { return add_control(p,L"EDIT",L"",ES_AUTOHSCROLL|WS_BORDER,x,y,w,h,id,WS_EX_CLIENTEDGE); }
HWND add_combo(HWND p, int x, int y, int w, int h, int id, std::initializer_list<const wchar_t*> values = {}) {
    HWND c=add_control(p,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL,x,y,w,h,id);
    for(const auto* v: values) SendMessageW(c,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(v));
    if(values.size()) SendMessageW(c,CB_SETCURSEL,0,0); return c;
}
HWND add_check(HWND p,const wchar_t* t,int x,int y,int w,int h,int id,bool checked=false,bool enabled=true) {
    HWND c=add_control(p,L"BUTTON",t,BS_AUTOCHECKBOX|WS_TABSTOP,x,y,w,h,id);
    SendMessageW(c,BM_SETCHECK,checked?BST_CHECKED:BST_UNCHECKED,0); EnableWindow(c,enabled); return c;
}
std::wstring text_of(int id) {
    HWND c=GetDlgItem(g_dlg,id); if(!c) return {};
    int n=GetWindowTextLengthW(c); std::wstring v(static_cast<size_t>(n)+1,L'\0'); GetWindowTextW(c,v.data(),n+1); v.resize(static_cast<size_t>(n)); return v;
}
void set_text(int id,const std::wstring& v) {
    HWND c=GetDlgItem(g_dlg,id); if(!c) return;
    wchar_t class_name[32]{}; GetClassNameW(c,class_name,32);
    if(_wcsicmp(class_name,L"ComboBox")==0) {
        LRESULT index=SendMessageW(c,CB_FINDSTRINGEXACT,static_cast<WPARAM>(-1),reinterpret_cast<LPARAM>(v.c_str()));
        if(index==CB_ERR) index=SendMessageW(c,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(v.c_str()));
        if(index!=CB_ERR) SendMessageW(c,CB_SETCURSEL,static_cast<WPARAM>(index),0);
    } else SetWindowTextW(c,v.c_str());
}
bool checked(int id) { return SendDlgItemMessageW(g_dlg,id,BM_GETCHECK,0,0)==BST_CHECKED; }
void enable(int id,bool value) { EnableWindow(GetDlgItem(g_dlg,id),value); }

std::filesystem::path current_module_path() {
    std::vector<wchar_t> buffer(512);
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (!length) return {};
        if (length < buffer.size() - 1) return std::filesystem::path(buffer.data(), buffer.data() + length);
        if (buffer.size() >= 32768) return {};
        buffer.resize(buffer.size() * 2);
    }
}

bool set_builder_startup(bool enabled, std::wstring& error) {
    HKEY key = nullptr;
    const LSTATUS opened = RegCreateKeyExW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr, 0,
        KEY_SET_VALUE, nullptr, &key, nullptr);
    if (opened != ERROR_SUCCESS) {
        error = L"无法打开当前用户的开机启动项（错误 " + std::to_wstring(opened) + L"）";
        return false;
    }
    constexpr wchar_t name[] = L"SindrePackBuilder";
    LSTATUS result = ERROR_SUCCESS;
    if (enabled) {
        const auto module = current_module_path();
        const std::wstring value = L"\"" + module.wstring() + L"\"";
        result = RegSetValueExW(key, name, 0, REG_SZ,
            reinterpret_cast<const BYTE*>(value.c_str()),
            static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    } else {
        result = RegDeleteValueW(key, name);
        if (result == ERROR_FILE_NOT_FOUND) result = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    if (result != ERROR_SUCCESS) {
        error = L"无法更新开机启动项（错误 " + std::to_wstring(result) + L"）";
        return false;
    }
    return true;
}

std::vector<std::wstring> parse_forwarded_arguments(const std::wstring& text) {
    std::vector<std::wstring> result;
    if (text.empty()) return result;
    const std::wstring command = L"packapp.exe " + text;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(command.c_str(), &argc);
    if (!argv) return result;
    for (int i = 1; i < argc; ++i) result.emplace_back(argv[i]);
    LocalFree(argv);
    return result;
}

void populate_entry_combos(const std::filesystem::path& source) {
    const int ids[] = {IDC_X86, IDC_X64};
    for (const int id : ids) {
        HWND combo = GetDlgItem(g_dlg, id);
        if (!combo) continue;
        SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    }
    std::error_code error;
    if (!std::filesystem::is_directory(source, error)) return;
    for (const auto& item : std::filesystem::recursive_directory_iterator(
             source, std::filesystem::directory_options::skip_permission_denied, error)) {
        if (error) break;
        if (!item.is_regular_file(error)) continue;
        const auto ext = item.path().extension().wstring();
        if (_wcsicmp(ext.c_str(), L".exe") != 0 && _wcsicmp(ext.c_str(), L".cmd") != 0 &&
            _wcsicmp(ext.c_str(), L".bat") != 0 && _wcsicmp(ext.c_str(), L".ps1") != 0 &&
            _wcsicmp(ext.c_str(), L".vbs") != 0) continue;
        const auto relative = item.path().lexically_relative(source).generic_wstring();
        for (const int id : ids) set_text(id, relative);
    }
    for (const int id : ids) {
        HWND combo = GetDlgItem(g_dlg, id);
        if (combo && SendMessageW(combo, CB_GETCURSEL, 0, 0) == CB_ERR)
            SendMessageW(combo, CB_SETCURSEL, 0, 0);
    }
}

std::wstring pick_file(HWND owner,const wchar_t* filter,bool save,const wchar_t* title=nullptr) {
    wchar_t path[MAX_PATH]{}; OPENFILENAMEW d{}; d.lStructSize=sizeof(d); d.hwndOwner=owner; d.lpstrFile=path;
    d.nMaxFile=MAX_PATH; d.lpstrFilter=filter; d.lpstrTitle=title; d.Flags=OFN_EXPLORER|OFN_HIDEREADONLY|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    return (save?GetSaveFileNameW(&d):GetOpenFileNameW(&d))?path:L"";
}
std::wstring pick_folder(HWND owner) {
    BROWSEINFOW bi{}; wchar_t display[MAX_PATH]{}; bi.hwndOwner=owner; bi.pszDisplayName=display; bi.lpszTitle=L"选择源文件夹";
    bi.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE|BIF_EDITBOX; PIDLIST_ABSOLUTE pidl=SHBrowseForFolderW(&bi); if(!pidl) return {};
    wchar_t path[MAX_PATH]{}; std::wstring result; if(SHGetPathFromIDListW(pidl,path)) result=path; CoTaskMemFree(pidl); return result;
}
void update_state() {
    const bool run=checked(IDC_RUN); enable(IDC_X86,false); enable(IDC_X86_FILE,false); enable(IDC_X64,run); enable(IDC_X64_FILE,run);
    const bool password=checked(IDC_PASSWORD); enable(IDC_AUTO_PASSWORD,password); const bool icon=checked(IDC_ICON_FILE);
    enable(IDC_ICON_COMBO,icon); enable(IDC_ICON_IMPORT,icon); const bool version=checked(IDC_VERSION);
    enable(IDC_VERSION_COMBO,version); enable(IDC_VERSION_EDIT,version); enable(IDC_VERSION_IMPORT,version);
    SetWindowPos(g_dlg,checked(IDC_TOP)?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE);
}

void set_child_position(int id, int x, int y, int w, int h, bool visible) {
    HWND control = GetDlgItem(g_dlg, id);
    if (!control) return;
    SetWindowPos(control, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(control, visible ? SW_SHOW : SW_HIDE);
}

void set_advanced_layout(bool open) {
    g_advanced_open = open;
    const int width = open ? 920 : 555;
    const int height = open ? 650 : 603;
    SetWindowPos(g_dlg, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER);
    ShowWindow(GetDlgItem(g_dlg, IDC_ADVANCED_PANEL), open ? SW_SHOW : SW_HIDE);
    ShowWindow(GetDlgItem(g_dlg, IDC_ADVANCED_TITLE), open ? SW_SHOW : SW_HIDE);
    SetWindowTextW(GetDlgItem(g_dlg, IDC_ADVANCED), open ? L"收起设置" : L"高级设置");

    const int hidden_left[] = {
        IDC_X86, IDC_X86_FILE, IDC_HIDE_RUN, IDC_ADMIN, IDC_BOOT, IDC_DELETE_RELEASE,
        IDC_SELF_DELETE, IDC_NOWAIT, IDC_MULTI, IDC_HIDE_DIR, IDC_HIDE_FILE, IDC_READONLY,
        IDC_OVERWRITE, IDC_OPEN_DIR, IDC_SHORTCUT, IDC_PASSWORD, IDC_AUTO_PASSWORD,
        IDC_ICON_FILE, IDC_ICON_COMBO, IDC_ICON_IMPORT, IDC_VERSION, IDC_VERSION_COMBO,
        IDC_VERSION_EDIT, IDC_VERSION_IMPORT, IDC_SPLASH_EDIT, IDC_SPLASH_FILE,
        IDC_URL_EDIT, IDC_TEXT_EDIT, 4128, 4161, 4165, 4167, 4194, 4195
    };
    for (const int id : hidden_left) ShowWindow(GetDlgItem(g_dlg, id), open ? SW_HIDE : SW_HIDE);
    if (!open) return;

    set_child_position(IDC_HIDE_RUN, 585, 66, 96, 24, true);
    set_child_position(IDC_ADMIN, 700, 66, 110, 24, true);
    set_child_position(IDC_BOOT, 585, 96, 96, 24, true);
    set_child_position(IDC_DELETE_RELEASE, 700, 96, 110, 24, true);
    set_child_position(IDC_SELF_DELETE, 585, 126, 96, 24, true);
    set_child_position(IDC_NOWAIT, 700, 126, 96, 24, true);
    set_child_position(IDC_MULTI, 585, 156, 96, 24, true);
    set_child_position(IDC_HIDE_DIR, 700, 156, 110, 24, true);
    set_child_position(IDC_HIDE_FILE, 585, 186, 110, 24, true);
    set_child_position(IDC_READONLY, 700, 186, 96, 24, true);
    set_child_position(IDC_OVERWRITE, 585, 216, 110, 24, true);
    set_child_position(IDC_OPEN_DIR, 700, 216, 110, 24, true);
    set_child_position(IDC_SHORTCUT, 585, 246, 96, 24, true);
    set_child_position(IDC_PASSWORD, 700, 246, 96, 24, true);
    set_child_position(IDC_AUTO_PASSWORD, 585, 276, 120, 24, true);
    set_child_position(IDC_ICON_FILE, 585, 326, 110, 24, true);
    set_child_position(IDC_ICON_COMBO, 585, 354, 210, 23, true);
    set_child_position(IDC_ICON_IMPORT, 805, 354, 80, 23, true);
    set_child_position(IDC_VERSION, 585, 390, 110, 24, true);
    set_child_position(IDC_VERSION_COMBO, 585, 418, 210, 23, true);
    set_child_position(IDC_VERSION_EDIT, 805, 418, 80, 23, true);
    set_child_position(IDC_VERSION_IMPORT, 805, 448, 80, 23, true);
    set_child_position(IDC_SPLASH_EDIT, 585, 484, 210, 23, true);
    set_child_position(IDC_SPLASH_FILE, 805, 484, 80, 23, true);
    set_child_position(IDC_URL_EDIT, 585, 520, 145, 23, true);
    set_child_position(IDC_TEXT_EDIT, 740, 520, 145, 23, true);
    update_state();
}

void create_controls(HWND h) {
    g_font=static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    add_check(h,L"本窗口置顶",17,2,84,19,IDC_TOP); add_check(h,L"提示按钮显示作用",106,2,115,19,IDC_TIPS); add_check(h,L"注册右键",222,2,70,19,IDC_REGISTER); add_control(h,L"BUTTON",L"高级设置",BS_PUSHBUTTON,300,1,82,21,IDC_ADVANCED); add_static(h,L"Sindre Pack",395,0,145,22,4103);
    add_static(h,L"源文件夹：",38,42,66,25,4106); add_combo(h,96,38,376,200,IDC_SOURCE); add_control(h,L"BUTTON",L"目录",BS_PUSHBUTTON,477,38,40,21,IDC_SOURCE_DIR);
    add_static(h,L"保存位置：",38,78,66,25,4109); add_combo(h,96,74,308,200,IDC_SAVE); add_check(h,L"开机运行",410,69,66,30,IDC_STARTUP); add_control(h,L"BUTTON",L"保存文件",BS_PUSHBUTTON,477,74,40,21,IDC_SAVE_FILE);
    add_static(h,L"内核：",38,125,45,25,4113); add_combo(h,74,121,67,200,IDC_KERNEL,{L"PECMD",L"7zSFX"}); add_static(h,L"参数：",165,125,45,25,4115); add_edit(h,202,120,188,23,IDC_PARAMS);
    add_static(h,L"兼容：",298,125,45,25,4117); add_combo(h,332,121,82,200,IDC_COMPAT,{L"-",L"XP",L"Win7",L"Win10"}); add_static(h,L"加壳：",414,125,45,25,4119); add_combo(h,449,121,67,200,IDC_PACKER,{L"不加壳"});
    add_static(h,L"程序位数：",38,160,66,25,4121); add_combo(h,98,156,115,200,IDC_BITS,{L"64位",L"32位",L"32位/64位自适应"}); add_static(h,L"压缩方式：",237,160,70,25,4123); add_combo(h,297,156,50,200,IDC_METHOD,{L"7z",L"cab"}); add_static(h,L"压缩级别：",370,160,70,25,4125); add_combo(h,430,156,86,200,IDC_LEVEL,{L"仅存储",L"极速压缩",L"快速压缩",L"标准压缩",L"最大压缩",L"极限压缩"});
    add_check(h,L"运行：",43,190,55,25,IDC_RUN,true); add_static(h,L"x86：",100,196,38,25,4128); add_combo(h,128,192,90,200,IDC_X86); add_control(h,L"BUTTON",L"选文件",BS_PUSHBUTTON,223,192,40,21,IDC_X86_FILE); add_static(h,L"x64：",283,196,38,25,4131); add_combo(h,312,192,90,200,IDC_X64); add_control(h,L"BUTTON",L"选文件",BS_PUSHBUTTON,407,192,40,21,IDC_X64_FILE); add_check(h,L"开机运行",452,188,66,30,IDC_BOOT);
    add_check(h,L"隐藏运行",38,236,70,30,IDC_HIDE_RUN); add_check(h,L"请求管理员",122,236,80,30,IDC_ADMIN,true); add_check(h,L"兼容算法",219,236,70,30,IDC_COMPAT_ALG,true); add_check(h,L"解压路径",306,236,70,30,IDC_EXTRACT_PATH,false,false); add_check(h,L"附加插入",392,236,48,30,IDC_APPEND,false,false); add_check(h,L"解压进度",452,236,76,30,IDC_PROGRESS,false,false);
    add_check(h,L"快捷方式",38,256,70,30,IDC_SHORTCUT,false,false); add_check(h,L"删除释放文件",120,256,98,30,IDC_DELETE_RELEASE,true); add_check(h,L"自我删除",225,256,72,30,IDC_SELF_DELETE); add_check(h,L"排除不需要打包的文件",308,256,143,30,IDC_EXCLUDE,false,false); add_check(h,L"不等待",464,256,60,30,IDC_NOWAIT);
    add_check(h,L"允许多开",38,280,76,30,IDC_MULTI,true); add_check(h,L"隐藏释放目录",123,280,114,30,IDC_HIDE_DIR,true); add_check(h,L"隐藏释放文件",246,280,126,30,IDC_HIDE_FILE,false,false); add_check(h,L"只读",322,280,60,30,IDC_READONLY); add_check(h,L"解压前删除目标文件夹",380,280,145,30,IDC_DELETE_TARGET);
    add_check(h,L"覆盖现有文件",38,304,102,30,IDC_OVERWRITE,true); add_check(h,L"解压后打开目录",150,304,113,30,IDC_OPEN_DIR); add_check(h,L"防修改",340,304,63,30,IDC_PROTECT); add_check(h,L"等待所有子进程",416,304,108,30,IDC_WAIT_CHILD,true,false);
    add_check(h,L"解压密码",38,332,76,30,IDC_PASSWORD); add_check(h,L"不弹框自动输入密码",130,332,104,30,IDC_AUTO_PASSWORD,false,false); add_check(h,L"提取压缩包需要密码",242,332,131,30,IDC_ARCHIVE_PASSWORD); add_check(h,L"禁止提取文件",376,332,90,30,IDC_NO_EXTRACT); add_check(h,L"变量",476,332,43,30,IDC_VARIABLE);
    add_static(h,L"闪屏图片:",38,365,77,25,4161); add_edit(h,117,368,355,22,IDC_SPLASH_EDIT); add_control(h,L"BUTTON",L"选图片",BS_PUSHBUTTON,477,368,40,20,IDC_SPLASH_FILE); add_static(h,L"显示",462,396,27,15,4195); add_static(h,L"秒",510,396,18,18,4194); add_edit(h,490,392,20,22,IDC_SPLASH); add_static(h,L"弹网址:",38,401,54,20,4165); add_edit(h,93,399,154,22,IDC_URL_EDIT); add_static(h,L"弹文本:",252,401,52,20,4167); add_edit(h,304,399,156,22,IDC_TEXT_EDIT);
    add_check(h,L"图标文件：",38,424,77,25,IDC_ICON_FILE,true); add_combo(h,117,427,355,200,IDC_ICON_COMBO); add_control(h,L"BUTTON",L"文件导入",BS_PUSHBUTTON,477,427,60,21,IDC_ICON_IMPORT); add_check(h,L"版本信息：",38,460,77,25,IDC_VERSION,true); add_combo(h,117,463,310,200,IDC_VERSION_COMBO); add_control(h,L"BUTTON",L"编辑",BS_PUSHBUTTON,429,463,47,21,IDC_VERSION_EDIT); add_control(h,L"BUTTON",L"文件导入",BS_PUSHBUTTON,477,463,60,21,IDC_VERSION_IMPORT);
    add_check(h,L"保存数据",22,508,70,21,IDC_SAVE_DATA); add_check(h,L"右键关联时自动制作",104,508,130,21,IDC_AUTO_MAKE); add_check(h,L"版本",246,508,40,21,IDC_VERSION_FLAG); add_control(h,L"BUTTON",L"提取/修改/创建",BS_PUSHBUTTON,265,508,100,28,IDC_MANAGE); add_control(h,L"BUTTON",L"制作",BS_PUSHBUTTON,373,508,55,28,IDC_BUILD); add_control(h,L"BUTTON",L"退出",BS_PUSHBUTTON,436,508,55,28,IDC_EXIT);
    HWND progress=add_control(h,PROGRESS_CLASSW,L"",WS_BORDER,21,530,314,20,IDC_PROGRESS_BAR); SendMessageW(progress,PBM_SETRANGE,0,MAKELPARAM(0,100)); add_check(h,L"完成后退出",342,530,78,21,IDC_EXIT_AFTER); add_check(h,L"完成后打开目录",427,530,101,21,IDC_OPEN_AFTER); add_static(h,L"关于 Sindre Pack",490,516,90,20,IDC_ABOUT);
    add_control(h,L"STATIC",L"",SS_ETCHEDHORZ,17,23,518,2,4180); add_control(h,L"STATIC",L"",SS_ETCHEDHORZ,17,108,518,2,4181); add_control(h,L"STATIC",L"",SS_ETCHEDHORZ,17,227,518,2,4182); add_control(h,L"STATIC",L"",SS_ETCHEDHORZ,17,365,518,2,4183); add_control(h,L"STATIC",L"",SS_ETCHEDHORZ,17,497,518,2,4184); add_control(h,L"STATIC",L"",SS_ETCHEDVERT,17,23,2,476,4185); add_control(h,L"STATIC",L"",SS_ETCHEDVERT,534,23,2,476,4186);
    add_control(h,L"STATIC",L"",SS_ETCHEDFRAME,560,24,330,590,IDC_ADVANCED_PANEL); add_static(h,L"高级设置",580,38,220,24,IDC_ADVANCED_TITLE);
    set_text(IDC_PACKER,L"不加壳"); set_text(IDC_BITS,L"64位"); set_text(IDC_LEVEL,L"极限压缩"); set_advanced_layout(false); update_state();
}

std::wstring file_version_string(const std::filesystem::path& path) {
    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &handle);
    if (!size) return {};
    std::vector<std::uint8_t> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return {};
    VS_FIXEDFILEINFO* info = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), L"\\\\", reinterpret_cast<void**>(&info), &length) || !info) return {};
    return std::to_wstring(HIWORD(info->dwProductVersionMS)) + L"." +
           std::to_wstring(LOWORD(info->dwProductVersionMS)) + L"." +
           std::to_wstring(HIWORD(info->dwProductVersionLS)) + L"." +
           std::to_wstring(LOWORD(info->dwProductVersionLS));
}

void build_output(HWND h) {
    const std::filesystem::path source = text_of(IDC_SOURCE);
    const std::wstring x86_text = text_of(IDC_X86);
    const std::wstring x64_text = text_of(IDC_X64);
    // The maintained release is x64. Keep the legacy x86 field visible for
    // old layouts, but always use the x64 entry when one is selected.
    const std::wstring entry_text = x64_text.empty() ? x86_text : x64_text;
    if (source.empty() || entry_text.empty()) {
        MessageBoxW(h, L"请先选择源文件夹并选择入口文件。", L"提示", MB_ICONINFORMATION);
        return;
    }
    std::filesystem::path entry(entry_text);
    if (entry.is_absolute()) {
        std::error_code relative_error;
        entry = std::filesystem::relative(entry, source, relative_error);
        if (relative_error) entry = entry.filename();
    }
    std::filesystem::path output = text_of(IDC_SAVE);
    if (output.empty()) {
        const auto selected = pick_file(h, L"可执行文件 (*.exe)\0*.exe\0所有文件 (*.*)\0*.*\0", true);
        if (selected.empty()) return;
        output = selected;
        set_text(IDC_SAVE, output.wstring());
    }
    if (output.extension().empty()) output += L".exe";
    sindre::pack::PackRequest request;
    request.source_dir = source;
    request.entry_point = entry.lexically_normal();
    request.output_exe = output;
    request.compression = text_of(IDC_METHOD) == L"7z" ? L"7z" : L"store";
    request.kernel = text_of(IDC_KERNEL);
    request.packer = text_of(IDC_PACKER);
    request.compression_level = text_of(IDC_LEVEL);
    const auto params = text_of(IDC_PARAMS);
    if (checked(IDC_PASSWORD)) request.archive_password = params;
    else request.forwarded_args = parse_forwarded_arguments(params);
    request.execute_entry = checked(IDC_RUN);
    request.hidden_run = checked(IDC_HIDE_RUN);
    request.request_admin = checked(IDC_ADMIN);
    request.run_at_startup = checked(IDC_BOOT);
    request.delete_release = checked(IDC_DELETE_RELEASE);
    request.self_delete = checked(IDC_SELF_DELETE);
    request.no_wait = checked(IDC_NOWAIT);
    request.allow_multiple = checked(IDC_MULTI);
    request.hide_release_dir = checked(IDC_HIDE_DIR);
    request.hide_release_files = checked(IDC_HIDE_FILE);
    request.overwrite = checked(IDC_OVERWRITE);
    request.read_only = checked(IDC_READONLY);
    request.open_release_dir = checked(IDC_OPEN_DIR);
    request.create_shortcut = checked(IDC_SHORTCUT);
    const auto icon = text_of(IDC_ICON_COMBO);
    if (checked(IDC_ICON_FILE) && !icon.empty()) request.icon_path = icon;
    if (checked(IDC_VERSION)) {
        const auto version = text_of(IDC_VERSION_COMBO);
        if (version.size() >= 3 && version.find_first_not_of(L"0123456789.") == std::wstring::npos)
            request.product_version = version;
        else if (!version.empty())
            request.product_version = file_version_string(version);
    }
    request.popup_url = text_of(IDC_URL_EDIT);
    request.popup_text = text_of(IDC_TEXT_EDIT);
    SendDlgItemMessageW(g_dlg, IDC_PROGRESS_BAR, PBM_SETPOS, 10, 0);
    const auto backend = sindre::pack::make_backend(sindre::pack::BackendKind::Sfx);
    std::wstring error;
    if (!backend->validate(request, error)) {
        SendDlgItemMessageW(g_dlg, IDC_PROGRESS_BAR, PBM_SETPOS, 0, 0);
        MessageBoxW(h, error.c_str(), L"制作失败", MB_ICONERROR);
        return;
    }
    SendDlgItemMessageW(g_dlg, IDC_PROGRESS_BAR, PBM_SETPOS, 35, 0);
    const auto result = backend->pack(request);
    SendDlgItemMessageW(g_dlg, IDC_PROGRESS_BAR, PBM_SETPOS, result.ok ? 100 : 0, 0);
    if (!result.ok) {
        MessageBoxW(h, result.error.c_str(), L"制作失败", MB_ICONERROR);
        return;
    }
    if (checked(IDC_OPEN_AFTER)) ShellExecuteW(h, L"open", output.parent_path().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    MessageBoxW(h, L"单文件制作完成。", L"提示", MB_ICONINFORMATION);
    if (checked(IDC_EXIT_AFTER)) DestroyWindow(h);
}

void create_manage_controls(HWND h) {
    add_check(h,L"本窗口置顶",19,32,79,14,5100); add_check(h,L"提示按钮显示作用",102,32,115,14,5101); add_check(h,L"注册右键",222,32,70,14,5102); add_static(h,L"CHINAPYG-mefcl-2024",302,28,235,19,5103);
    add_static(h,L"单文件：",24,67,60,22,5104); add_combo(h,88,64,340,180,MID_SINGLE_PATH); add_control(h,L"BUTTON",L"...",BS_PUSHBUTTON,432,64,42,22,MID_SINGLE_PICK); add_check(h,L"自动刷新",476,64,70,22,5105);
    add_static(h,L"压缩包：",24,103,60,22,5106); add_combo(h,88,100,340,180,MID_ARCHIVE_PATH); add_control(h,L"BUTTON",L"...",BS_PUSHBUTTON,432,100,42,22,MID_ARCHIVE_PICK); add_check(h,L"自动刷新",476,100,70,22,5107);
    add_static(h,L"修改配置：",24,139,72,22,5108); add_combo(h,88,136,340,180,MID_CONFIG_PATH); add_control(h,L"BUTTON",L"...",BS_PUSHBUTTON,432,136,42,22,MID_CONFIG_PICK); add_check(h,L"自动刷新",476,136,70,22,5109);
    add_static(h,L"SFX：",24,175,62,22,5110); add_combo(h,88,172,340,180,MID_SFX_PATH); add_control(h,L"BUTTON",L"...",BS_PUSHBUTTON,432,172,42,22,MID_SFX_PICK); add_check(h,L"自动刷新",476,172,70,22,5111);
    add_static(h,L"提取密码：",28,215,72,22,5112); add_edit(h,88,211,340,22,MID_PASSWORD_EDIT); add_combo(h,434,211,107,180,MID_PACKER,{L"     不加壳"});
    add_static(h,L"内置SFX：",28,251,60,19,5113); add_check(h,L"x86",88,246,42,22,MID_X86); add_check(h,L"x64",132,246,42,22,MID_X64); add_check(h,L"防止右键修改",222,246,104,22,5114); add_control(h,L"BUTTON",L"提取",BS_AUTORADIOBUTTON|WS_GROUP,372,246,54,22,MID_EXTRACT); add_control(h,L"BUTTON",L"修改/创建",BS_AUTORADIOBUTTON,470,246,83,22,MID_MODIFY); SendDlgItemMessageW(h,MID_EXTRACT,BM_SETCHECK,BST_CHECKED,0);
    add_edit(h,24,285,516,165,MID_SCRIPT); add_static(h,L"提示：可提取 7zSFX 制作的单文件！",44,477,214,22,5115); add_control(h,L"BUTTON",L"开始",BS_PUSHBUTTON,362,472,71,26,MID_START); add_control(h,L"BUTTON",L"关闭",BS_PUSHBUTTON,452,472,71,26,MID_CLOSE);
}

std::wstring quote_process_argument(const std::wstring& value) {
    std::wstring out = L"\"";
    for (const wchar_t c : value) {
        if (c == L'\\' || c == L'\"') out.push_back(L'\\');
        out.push_back(c);
    }
    out += L"\"";
    return out;
}

void manage_extract(HWND h) {
    const auto single = text_of(MID_SINGLE_PATH);
    if (single.empty()) {
        MessageBoxW(h, L"请选择要提取的单文件。", L"提示", MB_ICONINFORMATION);
        return;
    }
    auto destination = text_of(MID_ARCHIVE_PATH);
    if (destination.empty()) {
        destination = pick_folder(h);
        if (destination.empty()) return;
        set_text(MID_ARCHIVE_PATH, destination);
    }
    std::wstring native_entry;
    std::wstring native_password;
    std::wstring native_error;
    if (sindre::pack::extract_sfx_payload(single, destination, native_entry,
                                          native_password, native_error)) {
        MessageBoxW(h, L"单文件提取完成。", L"提示", MB_ICONINFORMATION);
        return;
    }
    const auto assets = sindre::pack::discover_source_assets();
    if (!assets) {
        MessageBoxW(h, L"找不到源码包中的 7z 解压组件。", L"提取失败", MB_ICONERROR);
        return;
    }
    SHELLEXECUTEINFOW info{sizeof(info)};
    info.fMask = SEE_MASK_NOCLOSEPROCESS;
    info.lpVerb = L"open";
    info.lpFile = assets->seven_zip_executable.c_str();
    const std::wstring arguments = L"x " + quote_process_argument(single) + L" -o" +
                                   quote_process_argument(destination) + L" -y";
    info.lpParameters = arguments.c_str();
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info)) {
        MessageBoxW(h, L"无法启动 7z 解压组件。", L"提取失败", MB_ICONERROR);
        return;
    }
    WaitForSingleObject(info.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(info.hProcess, &code);
    CloseHandle(info.hProcess);
    if (code != 0) {
        MessageBoxW(h, L"单文件提取失败，请检查文件格式。", L"提取失败", MB_ICONERROR);
        return;
    }
    MessageBoxW(h, L"单文件提取完成。", L"提示", MB_ICONINFORMATION);
}

bool make_manage_temp_directory(std::filesystem::path& directory) {
    wchar_t temp_path[MAX_PATH] = {};
    const DWORD length = GetTempPathW(MAX_PATH, temp_path);
    if (!length || length >= MAX_PATH) return false;
    wchar_t temp_file[MAX_PATH] = {};
    if (!GetTempFileNameW(temp_path, L"mng", 0, temp_file)) return false;
    DeleteFileW(temp_file);
    if (!CreateDirectoryW(temp_file, nullptr)) return false;
    directory = temp_file;
    return true;
}

void manage_modify_create(HWND h) {
    const auto single = text_of(MID_SINGLE_PATH);
    if (single.empty()) {
        MessageBoxW(h, L"请选择要修改或重新创建的单文件。", L"提示", MB_ICONINFORMATION);
        return;
    }
    auto output = text_of(MID_SFX_PATH);
    if (output.empty()) {
        output = pick_file(h, L"可执行文件 (*.exe)\0*.exe\0所有文件 (*.*)\0*.*\0", true);
        if (output.empty()) return;
        set_text(MID_SFX_PATH, output);
    }
    if (_wcsicmp(single.c_str(), output.c_str()) == 0) {
        MessageBoxW(h, L"输出文件不能覆盖输入单文件，请另选一个文件名。", L"提示", MB_ICONWARNING);
        return;
    }
    std::filesystem::path working;
    if (!make_manage_temp_directory(working)) {
        MessageBoxW(h, L"无法创建临时工作目录。", L"修改/创建失败", MB_ICONERROR);
        return;
    }
    std::wstring entry;
    std::wstring original_password;
    std::wstring error;
    const bool extracted = sindre::pack::extract_sfx_payload(single, working, entry,
                                                              original_password, error);
    if (!extracted) {
        std::error_code ignored;
        std::filesystem::remove_all(working, ignored);
        MessageBoxW(h, error.c_str(), L"修改/创建失败", MB_ICONERROR);
        return;
    }
    sindre::pack::PackRequest request;
    request.source_dir = working;
    request.entry_point = entry;
    request.output_exe = output;
    request.compression = L"7z";
    request.compression_level = L"标准压缩";
    request.packer = L"不加壳";
    const auto password = text_of(MID_PASSWORD_EDIT);
    request.archive_password = password.empty() ? original_password : password;
    request.overwrite = true;
    if (!text_of(MID_CONFIG_PATH).empty()) {
        set_text(MID_SCRIPT, L"已读取修改配置文件：\r\n" + text_of(MID_CONFIG_PATH) +
                              L"\r\n原始文件内容已保留，点击开始后重新封装。\r\n");
    }
    const auto backend = sindre::pack::make_backend(sindre::pack::BackendKind::Sfx);
    if (!backend->validate(request, error)) {
        std::error_code ignored;
        std::filesystem::remove_all(working, ignored);
        MessageBoxW(h, error.c_str(), L"修改/创建失败", MB_ICONERROR);
        return;
    }
    const auto result = backend->pack(request);
    std::error_code ignored;
    std::filesystem::remove_all(working, ignored);
    if (!result.ok) {
        MessageBoxW(h, result.error.c_str(), L"修改/创建失败", MB_ICONERROR);
        return;
    }
    MessageBoxW(h, L"单文件修改/创建完成。", L"提示", MB_ICONINFORMATION);
}

LRESULT CALLBACK manage_proc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    (void)l;
    if(msg==WM_COMMAND) { const int id=LOWORD(w); const int code=HIWORD(w); if(id==MID_CLOSE||id==IDCANCEL){DestroyWindow(h);g_manage=nullptr;return 0;} if((id==MID_SINGLE_PICK||id==MID_ARCHIVE_PICK||id==MID_CONFIG_PICK||id==MID_SFX_PICK)&&code==BN_CLICKED){const bool save=id==MID_SFX_PICK; const auto filter=save?L"可执行文件 (*.exe)\0*.exe\0所有文件 (*.*)\0*.*\0":L"所有文件 (*.*)\0*.*\0";auto p=pick_file(h,filter,save);if(!p.empty()){const int target=id==MID_SINGLE_PICK?MID_SINGLE_PATH:id==MID_ARCHIVE_PICK?MID_ARCHIVE_PATH:id==MID_CONFIG_PICK?MID_CONFIG_PATH:MID_SFX_PATH;set_text(target,p);}return 0;} if(id==MID_START&&code==BN_CLICKED){if(SendDlgItemMessageW(h,MID_EXTRACT,BM_GETCHECK,0,0)==BST_CHECKED) manage_extract(h); else manage_modify_create(h);return 0;} }
    if(msg==WM_CLOSE){DestroyWindow(h);g_manage=nullptr;return 0;} return DefWindowProcW(h,msg,w,l);
}

void open_manage(HWND owner) {
    if(g_manage){SetForegroundWindow(g_manage);return;}
    g_manage=CreateWindowExW(WS_EX_DLGMODALFRAME,L"SindreDialog",L"提取压缩包/修改单文件/创建单文件",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,566,515,owner,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!g_manage)return; SetWindowPos(g_manage,nullptr,0,0,566,515,SWP_NOMOVE|SWP_NOZORDER); create_manage_controls(g_manage); ShowWindow(g_manage,SW_SHOW); UpdateWindow(g_manage);
}

LRESULT CALLBACK window_proc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_CTLCOLORSTATIC && GetDlgCtrlID(reinterpret_cast<HWND>(l))==4103) {
        SetTextColor(reinterpret_cast<HDC>(w), RGB(255,0,0));
        SetBkMode(reinterpret_cast<HDC>(w), TRANSPARENT);
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_BTNFACE));
    }
    if(msg==WM_DROPFILES){
        HDROP drop=reinterpret_cast<HDROP>(w); POINT point{}; DragQueryPoint(drop,&point);
        const UINT count=DragQueryFileW(drop,0xffffffffu,nullptr,0);
        if(count>0){wchar_t path[MAX_PATH]{}; DragQueryFileW(drop,0,path,MAX_PATH); std::filesystem::path dropped(path);
            HWND child=ChildWindowFromPoint(h,point); const int target=child?GetDlgCtrlID(child):0; std::error_code drop_error;
            if(std::filesystem::is_directory(dropped,drop_error) && target!=IDC_X86 && target!=IDC_X64){set_text(IDC_SOURCE,dropped.wstring());populate_entry_combos(dropped);}
            else if(std::filesystem::is_regular_file(dropped,drop_error)){
                const auto ext=dropped.extension().wstring();
                if(target==IDC_ICON_COMBO || target==IDC_ICON_FILE) set_text(IDC_ICON_COMBO,dropped.wstring());
                else if(target==IDC_VERSION_COMBO || target==IDC_VERSION) set_text(IDC_VERSION_COMBO,dropped.wstring());
                else if(target==IDC_SPLASH_EDIT) set_text(IDC_SPLASH_EDIT,dropped.wstring());
                else if(target==IDC_X86) set_text(IDC_X86,dropped.wstring());
                else if(target==IDC_X64) set_text(IDC_X64,dropped.wstring());
                else if(ext==L".exe" || ext==L".cmd" || ext==L".bat" || ext==L".ps1" || ext==L".vbs") set_text(IDC_X64,dropped.wstring());
            }
        }
        DragFinish(drop); return 0;
    }
    if(msg==WM_COMMAND){const int id=LOWORD(w);const int code=HIWORD(w); if(id==IDC_EXIT||id==IDCANCEL){DestroyWindow(h);return 0;} if(id==IDC_ADVANCED&&code==BN_CLICKED){set_advanced_layout(!g_advanced_open);return 0;} if(id==IDC_STARTUP&&code==BN_CLICKED){std::wstring startup_error;if(!set_builder_startup(checked(IDC_STARTUP),startup_error)){SendDlgItemMessageW(h,IDC_STARTUP,BM_SETCHECK,checked(IDC_STARTUP)?BST_UNCHECKED:BST_CHECKED,0);MessageBoxW(h,startup_error.c_str(),L"开机运行",MB_ICONERROR);}return 0;} if((id==IDC_TOP||id==IDC_RUN||id==IDC_PASSWORD||id==IDC_ICON_FILE||id==IDC_VERSION)&&code==BN_CLICKED){update_state();return 0;} if(id==IDC_SOURCE_DIR&&code==BN_CLICKED){auto p=pick_folder(h);if(!p.empty()){set_text(IDC_SOURCE,p);populate_entry_combos(p);}return 0;} if(id==IDC_SAVE_FILE&&code==BN_CLICKED){auto p=pick_file(h,L"可执行文件 (*.exe)\0*.exe\0所有文件 (*.*)\0*.*\0",true);if(!p.empty())set_text(IDC_SAVE,p);return 0;} if((id==IDC_X86_FILE||id==IDC_X64_FILE||id==IDC_ICON_IMPORT||id==IDC_VERSION_IMPORT||id==IDC_VERSION_EDIT||id==IDC_SPLASH_FILE)&&code==BN_CLICKED){auto p=pick_file(h,L"rc、res、exe、dll、cpl\0*.rc;*.res;*.exe;*.dll;*.cpl\0所有文件 (*.*)\0*.*\0",false,(id==IDC_VERSION_EDIT||id==IDC_VERSION_IMPORT)?L"版本信息":nullptr);if(!p.empty()){const int target=id==IDC_X86_FILE?IDC_X86:id==IDC_X64_FILE?IDC_X64:id==IDC_ICON_IMPORT?IDC_ICON_COMBO:id==IDC_SPLASH_FILE?IDC_SPLASH_EDIT:IDC_VERSION_COMBO;set_text(target,p);}return 0;} if(id==IDC_BUILD&&code==BN_CLICKED){build_output(h);return 0;} if(id==IDC_MANAGE&&code==BN_CLICKED){open_manage(h);return 0;} if(id==IDC_ABOUT&&code==BN_CLICKED){MessageBoxW(h,L"Sindre Pack",L"关于",MB_ICONINFORMATION);return 0;}}
    if(msg==WM_CLOSE){DestroyWindow(h);return 0;}
    if(msg==WM_DESTROY){PostQuitMessage(0);return 0;}
    return DefWindowProcW(h,msg,w,l);
}
}

int run_command_line_modify(int argc, LPWSTR* argv) {
    if (argc < 4) return 2;
    std::filesystem::path working;
    if (!make_manage_temp_directory(working)) return 5;
    std::wstring entry;
    std::wstring original_password;
    std::wstring error;
    if (!sindre::pack::extract_sfx_payload(argv[2], working, entry, original_password, error)) {
        std::error_code ignored;
        std::filesystem::remove_all(working, ignored);
        return 3;
    }
    sindre::pack::PackRequest request;
    request.source_dir = working;
    request.entry_point = entry;
    request.output_exe = argv[3];
    request.compression = L"7z";
    request.compression_level = L"标准压缩";
    request.packer = L"不加壳";
    request.archive_password = original_password;
    for (int index = 4; index < argc; ++index) {
        if (_wcsicmp(argv[index], L"--password") == 0 && index + 1 < argc) {
            request.archive_password = argv[++index];
        }
    }
    const auto backend = sindre::pack::make_backend(sindre::pack::BackendKind::Sfx);
    const auto result = backend->validate(request, error) ? backend->pack(request)
                                                          : sindre::pack::PackResult{false, error};
    std::error_code ignored;
    std::filesystem::remove_all(working, ignored);
    return result.ok ? 0 : 4;
}

int run_command_line_pack() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return -1;
    const bool requested = argc >= 2 && _wcsicmp(argv[1], L"--pack") == 0;
    const bool requested_modify = argc >= 2 && _wcsicmp(argv[1], L"--modify") == 0;
    if (requested_modify) {
        const int result = run_command_line_modify(argc, argv);
        LocalFree(argv);
        return result;
    }
    if (!requested) { LocalFree(argv); return -1; }
    if (argc < 5) { LocalFree(argv); return 2; }
    sindre::pack::PackRequest request;
    request.source_dir = argv[2];
    request.entry_point = argv[3];
    request.output_exe = argv[4];
    request.compression = L"7z";
    for (int index = 5; index < argc; ++index) {
        if (_wcsicmp(argv[index], L"--store") == 0) request.compression = L"store";
        else if (_wcsicmp(argv[index], L"--hidden") == 0) request.hidden_run = true;
        else if (_wcsicmp(argv[index], L"--no-run") == 0) request.execute_entry = false;
        else if (_wcsicmp(argv[index], L"--admin") == 0) request.request_admin = true;
        else if (_wcsicmp(argv[index], L"--startup") == 0) request.run_at_startup = true;
        else if (_wcsicmp(argv[index], L"--no-wait") == 0) request.no_wait = true;
        else if (_wcsicmp(argv[index], L"--self-delete") == 0) request.self_delete = true;
        else if (_wcsicmp(argv[index], L"--keep-release") == 0) request.delete_release = false;
        else if (_wcsicmp(argv[index], L"--single-instance") == 0) request.allow_multiple = false;
        else if (_wcsicmp(argv[index], L"--open-release") == 0) request.open_release_dir = true;
        else if (_wcsicmp(argv[index], L"--hide-dir") == 0) request.hide_release_dir = true;
        else if (_wcsicmp(argv[index], L"--hide-files") == 0) request.hide_release_files = true;
        else if (_wcsicmp(argv[index], L"--readonly") == 0) request.read_only = true;
        else if (_wcsicmp(argv[index], L"--password") == 0 && index + 1 < argc) request.archive_password = argv[++index];
        else if (_wcsicmp(argv[index], L"--shortcut") == 0) request.create_shortcut = true;
    }
    LocalFree(argv);
    const auto backend = sindre::pack::make_backend(sindre::pack::BackendKind::Sfx);
    std::wstring error;
    if (!backend->validate(request, error)) return 3;
    const auto result = backend->pack(request);
    if (!result.ok) return 4;
    return 0;
}

int APIENTRY wWinMain(HINSTANCE instance,HINSTANCE, PWSTR,int) {
    // The builder carries the same RCDATA resource used by generated files.
    // Handle explicit maintenance commands before probing that resource, so
    // invoking the builder with --pack/--modify cannot be mistaken for a
    // packaged application and silently exit without publishing its output.
    int command_argc = 0;
    LPWSTR* command_argv = CommandLineToArgvW(GetCommandLineW(), &command_argc);
    const bool maintenance_command = command_argv && command_argc >= 2 &&
        (_wcsicmp(command_argv[1], L"--pack") == 0 ||
         _wcsicmp(command_argv[1], L"--modify") == 0);
    if (command_argv) LocalFree(command_argv);
    if (maintenance_command) return run_command_line_pack();
    int exit_code=0;std::wstring error; if(sindre::pack::try_run_embedded_sfx(exit_code,error)){if(!error.empty()){MessageBoxW(nullptr,error.c_str(),L"单文件制作工具",MB_ICONERROR);return 1;}return exit_code;}
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_PROGRESS_CLASS|ICC_STANDARD_CLASSES}; InitCommonControlsEx(&controls);
    WNDCLASSEXW wc{sizeof(wc)}; wc.lpfnWndProc=window_proc; wc.hInstance=instance; wc.hCursor=LoadCursorW(nullptr,IDC_ARROW); wc.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_BTNFACE+1); wc.lpszClassName=L"SindreDialog"; RegisterClassExW(&wc);
    HWND window=CreateWindowExW(WS_EX_DLGMODALFRAME,L"SindreDialog",L"<单文件制作工具> 64位 版本：7.0.2.3853",
                                WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_VISIBLE,
                                CW_USEDEFAULT,CW_USEDEFAULT,555,603,nullptr,nullptr,instance,nullptr);
    if(!window) return 1;
    g_dlg=window; SetWindowPos(window,nullptr,0,0,555,603,SWP_NOMOVE|SWP_NOZORDER); create_controls(window); DragAcceptFiles(window,TRUE); ShowWindow(window,SW_SHOW);
    MSG message{}; while(GetMessageW(&message,nullptr,0,0)>0){TranslateMessage(&message);DispatchMessageW(&message);} return static_cast<int>(message.wParam);
}










