/*
 * process-addon-capi.c
 * Pure C N-API implementation of ProcessManager native addon.
 * Exports a `ProcessManager` JS class whose instances expose window/process Win32 APIs.
 * Built as a .c file so the linker emits correct delay-load structure for node.exe.
 */

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <shobjidl.h>
#include <shlguid.h>
#include <shlwapi.h>
#include <exdisp.h>
#include <psapi.h>
#include <node_api.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ *
 *  Utility helpers                                                    *
 * ------------------------------------------------------------------ */

static void hwnd_to_str(HWND h, char *buf, size_t n) {
    snprintf(buf, n, "%p", (void*)h);
}

/* Parse a HWND from the hex pointer string produced by hwnd_to_str */
static HWND str_to_hwnd(const char *s) {
    return (HWND)(uintptr_t)strtoull(s, NULL, 16);
}

static HANDLE str_to_handle(const char *s) {
    return (HANDLE)(uintptr_t)strtoull(s, NULL, 16);
}

/* Convert wide string to UTF-8, returns number of bytes written (excl NUL) */
static int wide_to_utf8(const wchar_t *w, char *buf, int bufsize) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, buf, bufsize, NULL, NULL);
    return n > 0 ? n - 1 : 0;
}

/* Get one string argument from N-API callback info */
static napi_status get_string_arg(napi_env env, napi_callback_info info,
                                  size_t idx, char *buf, size_t bufsz,
                                  size_t argc_min, napi_value *argv_out,
                                  size_t *argc_out) {
    size_t argc = (idx + 1 > argc_min) ? idx + 1 : argc_min;
    napi_value argv_local[8];
    if (argc > 8) {
        return napi_invalid_arg;
    }
    napi_value *argv = argv_local;
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc_out) *argc_out = argc;
    if (argv_out) {
        for (size_t i = 0; i < argc; i++) argv_out[i] = argv[i];
    }
    size_t written;
    return napi_get_value_string_utf8(env, argv[idx], buf, bufsz, &written);
}

/* ------------------------------------------------------------------ *
 *  EnumWindows callback context                                       *
 * ------------------------------------------------------------------ */

typedef struct {
    napi_env env;
    napi_value arr;
    uint32_t count;
} EnumCtx;

static BOOL CALLBACK enum_proc(HWND hwnd, LPARAM lp) {
    EnumCtx *ctx = (EnumCtx*)lp;

    char hwnd_str[64];
    hwnd_to_str(hwnd, hwnd_str, sizeof(hwnd_str));

    wchar_t wbuf[512];
    char title[2048] = {0};
    GetWindowTextW(hwnd, wbuf, 512);
    wide_to_utf8(wbuf, title, sizeof(title));

    char classname[1024] = {0};
    GetClassNameW(hwnd, wbuf, 512);
    wide_to_utf8(wbuf, classname, sizeof(classname));

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);

    napi_value obj, v_hwnd, v_title, v_class, v_pid;
    napi_create_object(ctx->env, &obj);
    napi_create_string_utf8(ctx->env, hwnd_str, NAPI_AUTO_LENGTH, &v_hwnd);
    napi_create_string_utf8(ctx->env, title,    NAPI_AUTO_LENGTH, &v_title);
    napi_create_string_utf8(ctx->env, classname,NAPI_AUTO_LENGTH, &v_class);
    napi_create_uint32(ctx->env, (uint32_t)pid, &v_pid);

    napi_set_named_property(ctx->env, obj, "hwnd",      v_hwnd);
    napi_set_named_property(ctx->env, obj, "title",     v_title);
    napi_set_named_property(ctx->env, obj, "className", v_class);
    napi_set_named_property(ctx->env, obj, "processId", v_pid);
    napi_set_element(ctx->env, ctx->arr, ctx->count++, obj);
    return TRUE;
}

/* ------------------------------------------------------------------ *
 *  ProcessManager instance methods                                    *
 * ------------------------------------------------------------------ */

static napi_value pm_EnumWindows(napi_env env, napi_callback_info info) {
    napi_value arr;
    napi_create_array(env, &arr);
    EnumCtx ctx = { env, arr, 0 };
    EnumWindows(enum_proc, (LPARAM)&ctx);
    return arr;
}

static napi_value pm_ShowWindow(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2];
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);

    char hwnd_str[64];
    size_t len;
    napi_get_value_string_utf8(env, argv[0], hwnd_str, sizeof(hwnd_str), &len);
    int32_t cmd;
    napi_get_value_int32(env, argv[1], &cmd);

    HWND hwnd = str_to_hwnd(hwnd_str);
    BOOL ok = ShowWindow(hwnd, cmd);

    napi_value ret;
    napi_get_boolean(env, ok != 0, &ret);
    return ret;
}

static napi_value pm_IsWindow(napi_env env, napi_callback_info info) {
    char s[64]; size_t l;
    get_string_arg(env, info, 0, s, sizeof(s), 1, NULL, NULL);
    BOOL ok = IsWindow(str_to_hwnd(s));
    napi_value ret; napi_get_boolean(env, ok != 0, &ret);
    return ret;
}

static napi_value pm_IsWindowVisible(napi_env env, napi_callback_info info) {
    char s[64]; size_t l;
    get_string_arg(env, info, 0, s, sizeof(s), 1, NULL, NULL);
    BOOL ok = IsWindowVisible(str_to_hwnd(s));
    napi_value ret; napi_get_boolean(env, ok != 0, &ret);
    return ret;
}

static napi_value pm_IsHungAppWindow(napi_env env, napi_callback_info info) {
    char s[64]; size_t l;
    get_string_arg(env, info, 0, s, sizeof(s), 1, NULL, NULL);
    BOOL ok = IsHungAppWindow(str_to_hwnd(s));
    napi_value ret; napi_get_boolean(env, ok != 0, &ret);
    return ret;
}

static napi_value pm_GetWindowText(napi_env env, napi_callback_info info) {
    char s[64]; size_t l;
    get_string_arg(env, info, 0, s, sizeof(s), 1, NULL, NULL);
    wchar_t wbuf[512] = {0};
    GetWindowTextW(str_to_hwnd(s), wbuf, 512);
    char utf8[2048] = {0};
    wide_to_utf8(wbuf, utf8, sizeof(utf8));
    napi_value ret; napi_create_string_utf8(env, utf8, NAPI_AUTO_LENGTH, &ret);
    return ret;
}

static napi_value pm_GetClassName(napi_env env, napi_callback_info info) {
    char s[64]; size_t l;
    get_string_arg(env, info, 0, s, sizeof(s), 1, NULL, NULL);
    wchar_t wbuf[512] = {0};
    GetClassNameW(str_to_hwnd(s), wbuf, 512);
    char utf8[2048] = {0};
    wide_to_utf8(wbuf, utf8, sizeof(utf8));
    napi_value ret; napi_create_string_utf8(env, utf8, NAPI_AUTO_LENGTH, &ret);
    return ret;
}

static napi_value pm_GetWindowThreadProcessId(napi_env env, napi_callback_info info) {
    char s[64]; size_t len;
    get_string_arg(env, info, 0, s, sizeof(s), 1, NULL, NULL);
    DWORD pid = 0;
    DWORD tid = GetWindowThreadProcessId(str_to_hwnd(s), &pid);

    napi_value obj, v_tid, v_pid;
    napi_create_object(env, &obj);
    napi_create_uint32(env, (uint32_t)tid, &v_tid);
    napi_create_uint32(env, (uint32_t)pid, &v_pid);
    napi_set_named_property(env, obj, "threadId",  v_tid);
    napi_set_named_property(env, obj, "processId", v_pid);
    return obj;
}

static napi_value pm_GetExecutablePath(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1];
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    uint32_t pid;
    napi_get_value_uint32(env, argv[0], &pid);

    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    if (!h) {
        napi_value ret; napi_create_string_utf8(env, "", 0, &ret);
        return ret;
    }
    wchar_t wbuf[MAX_PATH] = {0};
    DWORD sz = MAX_PATH;
    BOOL ok = QueryFullProcessImageNameW(h, 0, wbuf, &sz);
    CloseHandle(h);

    char utf8[MAX_PATH * 3] = {0};
    if (ok) wide_to_utf8(wbuf, utf8, sizeof(utf8));
    napi_value ret; napi_create_string_utf8(env, utf8, NAPI_AUTO_LENGTH, &ret);
    return ret;
}

static napi_value pm_GetWindowLongPtr(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2];
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    char s[64]; size_t len;
    napi_get_value_string_utf8(env, argv[0], s, sizeof(s), &len);
    int32_t idx;
    napi_get_value_int32(env, argv[1], &idx);

    LONG_PTR lp = GetWindowLongPtrW(str_to_hwnd(s), idx);
    napi_value ret; napi_create_double(env, (double)lp, &ret);
    return ret;
}

static napi_value pm_GetWindow(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2];
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    char s[64]; size_t len;
    napi_get_value_string_utf8(env, argv[0], s, sizeof(s), &len);
    uint32_t cmd;
    napi_get_value_uint32(env, argv[1], &cmd);

    HWND result = GetWindow(str_to_hwnd(s), (UINT)cmd);
    if (!result) {
        napi_value null_val; napi_get_null(env, &null_val);
        return null_val;
    }
    char buf[64]; hwnd_to_str(result, buf, sizeof(buf));
    napi_value ret; napi_create_string_utf8(env, buf, NAPI_AUTO_LENGTH, &ret);
    return ret;
}

static napi_value pm_OpenProcess(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3];
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    uint32_t access; napi_get_value_uint32(env, argv[0], &access);
    bool inherit; napi_get_value_bool(env, argv[1], &inherit);
    uint32_t pid; napi_get_value_uint32(env, argv[2], &pid);

    HANDLE h = OpenProcess((DWORD)access, inherit ? TRUE : FALSE, (DWORD)pid);
    if (!h) {
        napi_value null_val; napi_get_null(env, &null_val);
        return null_val;
    }
    char buf[64]; snprintf(buf, sizeof(buf), "%p", h);
    napi_value ret; napi_create_string_utf8(env, buf, NAPI_AUTO_LENGTH, &ret);
    return ret;
}

static napi_value pm_CloseHandle(napi_env env, napi_callback_info info) {
    char s[64]; size_t len;
    get_string_arg(env, info, 0, s, sizeof(s), 1, NULL, NULL);
    BOOL ok = CloseHandle(str_to_handle(s));
    napi_value ret; napi_get_boolean(env, ok != 0, &ret);
    return ret;
}

static napi_value pm_QueryFullProcessImageName(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2];
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    char s[64]; size_t len;
    napi_get_value_string_utf8(env, argv[0], s, sizeof(s), &len);
    uint32_t flags; napi_get_value_uint32(env, argv[1], &flags);

    HANDLE h = str_to_handle(s);
    wchar_t wbuf[MAX_PATH] = {0};
    DWORD sz = MAX_PATH;
    BOOL ok = QueryFullProcessImageNameW(h, (DWORD)flags, wbuf, &sz);
    char utf8[MAX_PATH * 3] = {0};
    if (ok) wide_to_utf8(wbuf, utf8, sizeof(utf8));
    napi_value ret; napi_create_string_utf8(env, utf8, NAPI_AUTO_LENGTH, &ret);
    return ret;
}

/* ------------------------------------------------------------------ *
 *  Explorer folders (IShellWindows)                                   *
 * ------------------------------------------------------------------ */

/*
 * Resolves the folder path of a single shell window (one tab of an Explorer
 * window): IWebBrowser2 -> IServiceProvider -> IShellBrowser -> IShellView ->
 * IFolderView -> IShellFolder -> IPersistFolder2::GetCurFolder -> display name.
 */
static HRESULT folder_path_from_dispatch(IDispatch *disp, HWND *out_hwnd,
                                         wchar_t *out_path, UINT cch) {
    IWebBrowser2 *wb = NULL;
    IServiceProvider *sp = NULL;
    IShellBrowser *sb = NULL;
    IShellView *sv = NULL;
    IFolderView *fv = NULL;
    IShellFolder *folder = NULL;
    IPersistFolder2 *persist = NULL;
    LPITEMIDLIST pidl = NULL;
    SHANDLE_PTR lhwnd = 0;
    HRESULT hr;

    *out_hwnd = NULL;
    out_path[0] = L'\0';

    hr = IDispatch_QueryInterface(disp, &IID_IWebBrowser2, (void**)&wb);
    if (FAILED(hr) || !wb) return FAILED(hr) ? hr : E_NOINTERFACE;

    hr = IWebBrowser2_get_HWND(wb, &lhwnd);
    if (SUCCEEDED(hr)) *out_hwnd = (HWND)(LONG_PTR)lhwnd;
    hr = IWebBrowser2_QueryInterface(wb, &IID_IServiceProvider, (void**)&sp);
    IWebBrowser2_Release(wb);
    if (FAILED(hr) || !sp) return FAILED(hr) ? hr : E_NOINTERFACE;
    if (!*out_hwnd) { IServiceProvider_Release(sp); return E_FAIL; }

    hr = IServiceProvider_QueryService(sp, &SID_STopLevelBrowser,
                                       &IID_IShellBrowser, (void**)&sb);
    IServiceProvider_Release(sp);
    if (FAILED(hr) || !sb) return FAILED(hr) ? hr : E_NOINTERFACE;

    hr = IShellBrowser_QueryActiveShellView(sb, &sv);
    IShellBrowser_Release(sb);
    if (FAILED(hr) || !sv) return FAILED(hr) ? hr : E_NOINTERFACE;

    hr = IShellView_QueryInterface(sv, &IID_IFolderView, (void**)&fv);
    IShellView_Release(sv);
    if (FAILED(hr) || !fv) return FAILED(hr) ? hr : E_NOINTERFACE;

    hr = IFolderView_GetFolder(fv, &IID_IShellFolder, (void**)&folder);
    IFolderView_Release(fv);
    if (FAILED(hr) || !folder) return FAILED(hr) ? hr : E_NOINTERFACE;

    hr = IShellFolder_QueryInterface(folder, &IID_IPersistFolder2, (void**)&persist);
    if (SUCCEEDED(hr) && persist) {
        hr = IPersistFolder2_GetCurFolder(persist, &pidl);
        IPersistFolder2_Release(persist);
    }
    if (SUCCEEDED(hr) && pidl) {
        PWSTR name = NULL;
        hr = SHGetNameFromIDList(pidl, SIGDN_DESKTOPABSOLUTEPARSING, &name);
        if (SUCCEEDED(hr) && name) {
            if (name[0]) lstrcpynW(out_path, name, (int)cch);
            CoTaskMemFree(name);
        }
        CoTaskMemFree(pidl);
    }

    IShellFolder_Release(folder);
    return hr;
}

static napi_value pm_GetExplorerFolders(napi_env env, napi_callback_info info) {
    /* COM is initialized at most once per process: the CoInitializeEx /
     * CoUninitialize round-trip costs hundreds of ms, and this runs on the
     * hide hot path. The process exit reclaims it. */
    static BOOL com_ready = FALSE;
    static BOOL com_state = -1; /* -1 = not tried, 0 = unavailable, 1 = ready */
    napi_value arr;
    HRESULT hr;
    IShellWindows *sw = NULL;

    napi_create_array(env, &arr);
    (void)info;

    if (com_state == 0) return arr;
    if (!com_ready) {
        hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE) {
            com_ready = TRUE;
            com_state = 1;
        } else {
            com_state = 0;
            return arr;
        }
    }

    hr = CoCreateInstance(&CLSID_ShellWindows, NULL, CLSCTX_ALL,
                          &IID_IShellWindows, (void**)&sw);
    if (SUCCEEDED(hr) && sw) {
        long count = 0;
        long i;
        uint32_t index = 0;
        if (SUCCEEDED(IShellWindows_get_Count(sw, &count))) {
            for (i = 0; i < count; i++) {
                VARIANT vi;
                IDispatch *disp = NULL;
                HWND hwnd = NULL;
                wchar_t path[MAX_PATH];
                napi_value obj, hwnd_val, path_val;
                char hwnd_buf[64];
                char utf8[MAX_PATH * 3];

                VariantInit(&vi);
                V_VT(&vi) = VT_I4;
                V_I4(&vi) = i;

                hr = IShellWindows_Item(sw, vi, &disp);
                if (FAILED(hr) || !disp) continue;

                hr = folder_path_from_dispatch(disp, &hwnd, path, MAX_PATH);
                IDispatch_Release(disp);
                if (FAILED(hr) || !hwnd || !path[0]) continue;
                if (!IsWindowVisible(hwnd)) continue;

                hwnd_to_str(hwnd, hwnd_buf, sizeof(hwnd_buf));
                utf8[0] = '\0';
                wide_to_utf8(path, utf8, sizeof(utf8));

                if (napi_create_object(env, &obj) != napi_ok) continue;
                napi_create_string_utf8(env, hwnd_buf, NAPI_AUTO_LENGTH, &hwnd_val);
                napi_create_string_utf8(env, utf8, NAPI_AUTO_LENGTH, &path_val);
                napi_set_named_property(env, obj, "hwnd", hwnd_val);
                napi_set_named_property(env, obj, "path", path_val);
                napi_set_element(env, arr, index++, obj);
            }
        }
        IShellWindows_Release(sw);
    }

    return arr;
}

/* ------------------------------------------------------------------ *
 *  Hidden path detection                                              *
 * ------------------------------------------------------------------ */

/*
 * True when the path itself or any of its ancestors carries
 * FILE_ATTRIBUTE_HIDDEN (the Windows "Oculto" attribute).
 */
static napi_value pm_IsHiddenPath(napi_env env, napi_callback_info info) {
    char utf8[MAX_PATH * 3];
    wchar_t wpath[MAX_PATH];
    size_t len = 0;
    BOOL hidden = FALSE;
    size_t i;
    napi_value ret;

    utf8[0] = '\0';
    if (get_string_arg(env, info, 0, utf8, sizeof(utf8), 1, NULL, NULL) != napi_ok) {
        utf8[0] = '\0';
    }

    if (utf8[0] && MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wpath, MAX_PATH) > 0) {
        size_t total = wcslen(wpath);
        /* Volume roots report Hidden|System by design: a path that *ends* on a
         * separator is a root and must never be treated as hidden. */
        BOOL ends_with_separator = total > 0 &&
            (wpath[total - 1] == L'\\' || wpath[total - 1] == L'/');
        for (i = 0; wpath[i] && !hidden; i++) {
            if (wpath[i] == L'\\' || wpath[i] == L'/') {
                wchar_t saved = wpath[i];
                size_t part_len;
                DWORD attrs;

                wpath[i] = L'\0';
                part_len = wcslen(wpath);
                /* Roots ("C:", "\\\\", "\\\\server") carry no useful attribute. */
                if (part_len >= 2 && wpath[part_len - 1] != L':') {
                    attrs = GetFileAttributesW(wpath);
                    if (attrs != INVALID_FILE_ATTRIBUTES &&
                        (attrs & FILE_ATTRIBUTE_HIDDEN)) hidden = TRUE;
                }
                wpath[i] = saved;
            }
        }
        if (!hidden && !ends_with_separator) {
            DWORD attrs = GetFileAttributesW(wpath);
            if (attrs != INVALID_FILE_ATTRIBUTES &&
                (attrs & FILE_ATTRIBUTE_HIDDEN)) hidden = TRUE;
        }
    }

    napi_get_boolean(env, hidden, &ret);
    return ret;
}

/* ------------------------------------------------------------------ *
 *  ProcessManager constructor (no per-instance state)                *
 * ------------------------------------------------------------------ */

static napi_value pm_Constructor(napi_env env, napi_callback_info info) {
    napi_value this_val;
    napi_get_cb_info(env, info, NULL, NULL, &this_val, NULL);
    return this_val;
}

/* ------------------------------------------------------------------ *
 *  Module init                                                        *
 * ------------------------------------------------------------------ */

static napi_value Init(napi_env env, napi_value exports) {
    napi_property_descriptor methods[] = {
        { "enumWindows",               NULL, pm_EnumWindows,               NULL, NULL, NULL, napi_default, NULL },
        { "showWindow",                NULL, pm_ShowWindow,                NULL, NULL, NULL, napi_default, NULL },
        { "isWindow",                  NULL, pm_IsWindow,                  NULL, NULL, NULL, napi_default, NULL },
        { "isWindowVisible",           NULL, pm_IsWindowVisible,           NULL, NULL, NULL, napi_default, NULL },
        { "isHungAppWindow",           NULL, pm_IsHungAppWindow,           NULL, NULL, NULL, napi_default, NULL },
        { "getWindowText",             NULL, pm_GetWindowText,             NULL, NULL, NULL, napi_default, NULL },
        { "getClassName",              NULL, pm_GetClassName,              NULL, NULL, NULL, napi_default, NULL },
        { "getWindowThreadProcessId",  NULL, pm_GetWindowThreadProcessId,  NULL, NULL, NULL, napi_default, NULL },
        { "getExecutablePath",         NULL, pm_GetExecutablePath,         NULL, NULL, NULL, napi_default, NULL },
        { "getWindowLongPtr",          NULL, pm_GetWindowLongPtr,          NULL, NULL, NULL, napi_default, NULL },
        { "getWindow",                 NULL, pm_GetWindow,                 NULL, NULL, NULL, napi_default, NULL },
        { "openProcess",               NULL, pm_OpenProcess,               NULL, NULL, NULL, napi_default, NULL },
        { "closeHandle",               NULL, pm_CloseHandle,               NULL, NULL, NULL, napi_default, NULL },
        { "queryFullProcessImageName", NULL, pm_QueryFullProcessImageName, NULL, NULL, NULL, napi_default, NULL },
        { "getExplorerFolders",        NULL, pm_GetExplorerFolders,        NULL, NULL, NULL, napi_default, NULL },
        { "isHiddenPath",              NULL, pm_IsHiddenPath,              NULL, NULL, NULL, napi_default, NULL },
    };

    napi_value ctor;
    napi_define_class(env, "ProcessManager", NAPI_AUTO_LENGTH, pm_Constructor,
                      NULL, sizeof(methods) / sizeof(methods[0]), methods, &ctor);
    napi_set_named_property(env, exports, "ProcessManager", ctor);
    return exports;
}

NAPI_MODULE(NODE_GYP_MODULE_NAME, Init)
