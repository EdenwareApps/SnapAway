#include <windows.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <iostream>
#include <utility>

static std::string Base64Decode(const std::string &in) {
    std::string out;
    std::vector<int> T(256, -1);
    for (int i = 0; i < 64; i++) T["ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"[i]] = i;
    int val = 0, valb = -8;
    for (unsigned char c : in) {
        if (T[c] == -1) break;
        val = (val << 6) + T[c];
        valb += 6;
        if (valb >= 0) {
            out.push_back(char((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return out;
}

static std::string Utf16ToUtf8(const std::wstring &wstr) {
    if (wstr.empty()) return std::string();
    int size_needed = WideCharToMultiByte(CP_UTF8, 0, wstr.data(), (int)wstr.size(), NULL, 0, NULL, NULL);
    std::string strTo(size_needed, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.data(), (int)wstr.size(), &strTo[0], size_needed, NULL, NULL);
    return strTo;
}

static std::wstring Utf8ToUtf16(const std::string &str) {
    if (str.empty()) return std::wstring();
    int size_needed = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), (int)str.size(), NULL, 0);
    std::wstring wstrTo(size_needed, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), (int)str.size(), &wstrTo[0], size_needed);
    return wstrTo;
}

static std::string JsonUnescape(const std::string &s) {
    // O payload é JSON: caminhos chegam como "C:\\Users\\..." e precisam voltar a
    // "C:\Users\..." antes de irem para o registro, senão o valor gravado não é igual
    // ao que getLoginItemSettings espera encontrar.
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\' || i + 1 >= s.size()) {
            out += s[i];
            continue;
        }
        char c = s[++i];
        switch (c) {
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                unsigned code = 0;
                bool ok = (i + 4 < s.size());
                for (int k = 1; ok && k <= 4; ++k) {
                    char h = s[i + k];
                    code <<= 4;
                    if (h >= '0' && h <= '9') code |= (unsigned)(h - '0');
                    else if (h >= 'a' && h <= 'f') code |= (unsigned)(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') code |= (unsigned)(h - 'A' + 10);
                    else ok = false;
                }
                if (ok) {
                    i += 4;
                    if (code < 0x80) {
                        out += (char)code;
                    } else if (code < 0x800) {
                        out += (char)(0xC0 | (code >> 6));
                        out += (char)(0x80 | (code & 0x3F));
                    } else {
                        out += (char)(0xE0 | (code >> 12));
                        out += (char)(0x80 | ((code >> 6) & 0x3F));
                        out += (char)(0x80 | (code & 0x3F));
                    }
                }
                break;
            }
            default: out += c; break; // \\, \" e \/ chegam aqui
        }
    }
    return out;
}

static std::string GetArgValue(const std::string &payload, const std::string &key) {
    auto pos = payload.find("\"" + key + "\"");
    if (pos == std::string::npos) return "";
    auto colon = payload.find(':', pos + key.size() + 2);
    if (colon == std::string::npos) return "";
    auto quote1 = payload.find('"', colon);
    if (quote1 == std::string::npos) return "";
    std::string raw;
    bool escaped = false;
    for (size_t i = quote1 + 1; i < payload.size(); ++i) {
        char c = payload[i];
        if (escaped) {
            raw += '\\';
            raw += c;
            escaped = false;
            continue;
        }
        if (c == '\\') {
            escaped = true;
            continue;
        }
        if (c == '"') break;
        raw += c;
    }
    return JsonUnescape(raw);
}

static std::vector<std::string> SplitComma(const std::string &s) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    std::string item;
    while (std::getline(ss, item, ',')) {
        if (!item.empty()) out.push_back(item);
    }
    return out;
}

struct RecoveryIdentity { std::string hwnd; DWORD pid; DWORD tid; unsigned long token; };
static std::vector<RecoveryIdentity> ParseRecoveryWindows(const std::string &payload) {
    std::vector<RecoveryIdentity> out;
    const std::string raw = GetArgValue(payload, "windows");
    size_t pos = 0;
    while ((pos = raw.find("\"hwnd\"", pos)) != std::string::npos) {
        auto field = [&](const char *name) -> std::string {
            const std::string key = std::string("\"") + name + "\"";
            size_t k = raw.find(key, pos);
            if (k == std::string::npos) return "";
            size_t colon = raw.find(':', k + key.size());
            if (colon == std::string::npos) return "";
            size_t value = colon + 1;
            while (value < raw.size() && isspace(static_cast<unsigned char>(raw[value]))) ++value;
            if (value >= raw.size()) return "";
            if (raw[value] == '"') {
                size_t end = value + 1;
                bool escaped = false;
                for (; end < raw.size(); ++end) {
                    if (escaped) { escaped = false; continue; }
                    if (raw[end] == '\\') { escaped = true; continue; }
                    if (raw[end] == '"') return raw.substr(value + 1, end - value - 1);
                }
                return "";
            }
            size_t end = value;
            while (end < raw.size() && raw[end] != ',' && raw[end] != '}') ++end;
            while (end > value && isspace(static_cast<unsigned char>(raw[end - 1]))) --end;
            return raw.substr(value, end - value);
        };
        RecoveryIdentity item{};
        item.hwnd = field("hwnd");
        item.pid = (DWORD)strtoul(field("pid").c_str(), nullptr, 10);
        item.tid = (DWORD)strtoul(field("tid").c_str(), nullptr, 10);
        item.token = strtoul(field("token").c_str(), nullptr, 10);
        if (!item.hwnd.empty() && item.pid && item.tid && item.token) out.push_back(item);
        pos += 6;
    }
    return out;
}

static std::wstring RecoveryDirectory(const std::string &overridePath) {
    if (!overridePath.empty()) {
        std::wstring dir = Utf8ToUtf16(overridePath);
        return dir;
    }
    wchar_t *local = nullptr;
    size_t length = 0;
    if (_wdupenv_s(&local, &length, L"LOCALAPPDATA") != 0 || !local) return L"";
    std::wstring dir(local); free(local);
    dir += L"\\SnapAway\\Data\\window-recovery";
    return dir;
}

static bool AtomicWrite(const std::wstring &file, const std::string &json, DWORD *failureError = nullptr) {
    std::wstring temp = file + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    HANDLE h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (failureError) *failureError = GetLastError();
        return false;
    }
    DWORD written = 0;
    bool ok = WriteFile(h, json.data(), (DWORD)json.size(), &written, nullptr) != FALSE;
    DWORD writeError = ok ? ERROR_SUCCESS : GetLastError();
    if (ok && written != json.size()) { ok = false; writeError = ERROR_WRITE_FAULT; }
    if (ok && !FlushFileBuffers(h)) { ok = false; writeError = GetLastError(); }
    CloseHandle(h);
    if (!ok) {
        if (failureError) *failureError = writeError;
        DeleteFileW(temp.c_str()); return false;
    }
    if (!MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        if (failureError) *failureError = GetLastError();
        DeleteFileW(temp.c_str()); return false;
    }
    return true;
}

static bool WriteRecoveryRecord(const RecoveryIdentity &id, const std::wstring &dir, DWORD *failureError = nullptr) {
    const size_t root = dir.find(L":\\");
    if (root == std::wstring::npos) {
        if (failureError) *failureError = ERROR_BAD_PATHNAME;
        return false;
    }
    std::wstring current = dir.substr(0, root + 2);
    size_t pos = root + 2;
    while (pos <= dir.size()) {
        size_t end = dir.find(L'\\', pos);
        if (end == std::wstring::npos) end = dir.size();
        if (end > pos) {
            current += dir.substr(pos, end - pos);
            if (!CreateDirectoryW(current.c_str(), nullptr)) {
                DWORD error = GetLastError();
                if (error != ERROR_ALREADY_EXISTS) {
                    if (failureError) *failureError = error;
                    return false;
                }
            }
            current += L"\\";
        }
        if (end == dir.size()) break;
        pos = end + 1;
    }
    wchar_t key[32]; swprintf_s(key, L"%016llX", _strtoui64(id.hwnd.c_str(), nullptr, 10));
    const std::wstring path = dir + L"\\" + key + L".json";
    const std::string body = "{\"pid\":" + std::to_string(id.pid) + ",\"tid\":" + std::to_string(id.tid) + ",\"token\":" + std::to_string(id.token) + "}";
    return AtomicWrite(path, body, failureError);
}

// Resolve a lista de HWNDs a partir de `hwnd` (único) e/ou `hwnds` (lista
// separada por vírgula, em decimal). Usado por hide-window/show-window para
// processar várias janelas numa única invocação elevada (um só prompt de UAC).
static std::vector<std::string> ResolveHwndList(const std::string &payload) {
    std::vector<std::string> out;
    std::string single = GetArgValue(payload, "hwnd");
    std::string list = GetArgValue(payload, "hwnds");
    if (!single.empty()) out.push_back(single);
    if (!list.empty()) {
        auto parts = SplitComma(list);
        out.insert(out.end(), parts.begin(), parts.end());
    }
    return out;
}

static std::string resultFailedList(const std::string &code, const std::vector<std::string> &failed) {
    std::ostringstream s;
    s << "{\"success\":false,\"code\":\"" << code << "\",\"failed\":[";
    for (size_t i = 0; i < failed.size(); i++) {
        if (i) s << ",";
        s << "\"" << failed[i] << "\"";
    }
    s << "]}";
    return s.str();
}

static std::string JsonEscape(const std::string &value) {
    std::string out;
    for (unsigned char c : value) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c >= 0x20) out += (char)c;
    }
    return out;
}

static std::string UserObjectName(HANDLE object) {
    if (!object) return "unavailable";
    DWORD bytes = 0;
    GetUserObjectInformationW(object, UOI_NAME, nullptr, 0, &bytes);
    if (!bytes) return "unavailable";
    std::vector<wchar_t> buffer((bytes / sizeof(wchar_t)) + 1, L'\0');
    if (!GetUserObjectInformationW(object, UOI_NAME, buffer.data(), bytes, &bytes)) return "unavailable";
    return Utf16ToUtf8(buffer.data());
}

static std::string IntegrityLabel(HANDLE process) {
    HANDLE token = nullptr;
    if (!process || !OpenProcessToken(process, TOKEN_QUERY, &token)) return "unavailable";
    DWORD bytes = 0;
    GetTokenInformation(token, TokenIntegrityLevel, nullptr, 0, &bytes);
    std::string label = "unavailable";
    if (bytes) {
        std::vector<unsigned char> buffer(bytes);
        if (GetTokenInformation(token, TokenIntegrityLevel, buffer.data(), bytes, &bytes)) {
            auto integrity = reinterpret_cast<TOKEN_MANDATORY_LABEL *>(buffer.data());
            PSID sid = integrity->Label.Sid;
            if (sid && IsValidSid(sid)) {
                UCHAR count = *GetSidSubAuthorityCount(sid);
                if (count) {
                    DWORD rid = *GetSidSubAuthority(sid, count - 1);
                    if (rid < SECURITY_MANDATORY_MEDIUM_RID) label = "low";
                    else if (rid < SECURITY_MANDATORY_HIGH_RID) label = "medium";
                    else if (rid < SECURITY_MANDATORY_SYSTEM_RID) label = "high";
                    else label = "system";
                }
            }
        }
    }
    CloseHandle(token);
    return label;
}

static DWORD SessionId(DWORD pid) {
    DWORD session = 0;
    return pid && ProcessIdToSessionId(pid, &session) ? session : MAXDWORD;
}

static std::string CurrentElevationType() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return "unavailable";
    TOKEN_ELEVATION_TYPE type = TokenElevationTypeDefault;
    DWORD bytes = 0;
    const bool ok = GetTokenInformation(token, TokenElevationType, &type, sizeof(type), &bytes) != FALSE;
    CloseHandle(token);
    if (!ok) return "unavailable";
    if (type == TokenElevationTypeFull) return "full";
    if (type == TokenElevationTypeLimited) return "limited";
    return "default";
}

static std::string DiagnosticSecurityContext(DWORD targetPid, DWORD targetTid) {
    DWORD helperSession = SessionId(GetCurrentProcessId());
    DWORD targetSession = SessionId(targetPid);
    HANDLE target = targetPid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, targetPid) : nullptr;
    std::ostringstream s;
    s << "{\"helperPid\":" << GetCurrentProcessId()
      << ",\"helperSession\":" << helperSession
      << ",\"helperIntegrity\":\"" << JsonEscape(IntegrityLabel(GetCurrentProcess()))
      << "\",\"helperElevationType\":\"" << CurrentElevationType()
      << "\",\"windowStation\":\"" << JsonEscape(UserObjectName(GetProcessWindowStation()))
      << "\",\"helperDesktop\":\"" << JsonEscape(UserObjectName(GetThreadDesktop(GetCurrentThreadId())))
      << "\",\"targetPid\":" << targetPid
      << ",\"targetTid\":" << targetTid
      << ",\"targetSession\":" << targetSession
      << ",\"targetIntegrity\":\"" << JsonEscape(IntegrityLabel(target))
      << "\",\"targetDesktop\":\"" << JsonEscape(UserObjectName(targetTid ? GetThreadDesktop(targetTid) : nullptr))
      << "\",\"targetProcessOpen\":" << (target ? "true" : "false") << "}";
    if (target) CloseHandle(target);
    return s.str();
}

struct HideDiagnostic {
    std::string hwnd;
    std::string stage;
    std::string detail;
    DWORD pid = 0;
    DWORD tid = 0;
    DWORD expectedPid = 0;
    DWORD expectedTid = 0;
    DWORD session = 0;
    BOOL visibleBefore = FALSE;
    BOOL visibleAfter = FALSE;
    DWORD win32Error = ERROR_SUCCESS;
    std::string securityContext;
};

static std::string resultHideFailed(const std::vector<std::string> &failed, const std::vector<HideDiagnostic> &diagnostics) {
    std::ostringstream s;
    s << "{\"success\":false,\"code\":\"HIDE_FAILED\",\"failed\":[";
    for (size_t i = 0; i < failed.size(); ++i) {
        if (i) s << ",";
        s << "\"" << JsonEscape(failed[i]) << "\"";
    }
    s << "],\"diagnostics\":[";
    for (size_t i = 0; i < diagnostics.size(); ++i) {
        const auto &d = diagnostics[i];
        if (i) s << ",";
        s << "{\"hwnd\":\"" << JsonEscape(d.hwnd)
          << "\",\"stage\":\"" << JsonEscape(d.stage)
          << "\",\"detail\":\"" << JsonEscape(d.detail)
          << "\",\"pid\":" << d.pid << ",\"tid\":" << d.tid
          << ",\"expectedPid\":" << d.expectedPid << ",\"expectedTid\":" << d.expectedTid
          << ",\"session\":" << d.session << ",\"visibleBefore\":" << (d.visibleBefore ? "true" : "false")
          << ",\"visibleAfter\":" << (d.visibleAfter ? "true" : "false")
          << ",\"win32Error\":" << d.win32Error << ",\"securityContext\":"
          << (d.securityContext.empty() ? "null" : d.securityContext) << "}";
    }
    s << "]}";
    return s.str();
}

static std::string resultError(const std::string &code, const std::string &message) {
    std::ostringstream s;
    s << "{\"success\":false,\"code\":\"" << code << "\",\"message\":\"";
    for (char c : message) {
        if (c == '\\') s << "\\\\";
        else if (c == '"') s << "\\\"";
        else if (c == '\n') s << "\\n";
        else s << c;
    }
    s << "\"}";
    return s.str();
}

static std::string resultOk() {
    return "{\"success\":true}";
}

static void WriteResult(const std::wstring &path, const std::string &body) {
    std::ofstream out(Utf16ToUtf8(path), std::ios::out | std::ios::trunc);
    if (out.is_open()) {
        out << body;
    }
}

static void EnsureDpiAwareness() {
    typedef BOOL (WINAPI *SetProcessDpiAwarenessContextFn)(HANDLE);
    typedef HRESULT (WINAPI *SetProcessDpiAwarenessFn)(int);

    const HANDLE dpiAwarenessContextPerMonitorAwareV2 = (HANDLE)-4;
    const int PROCESS_PER_MONITOR_DPI_AWARE = 2;

    HMODULE user32 = LoadLibraryW(L"user32.dll");
    if (user32) {
        auto setDpiContext = (SetProcessDpiAwarenessContextFn)GetProcAddress(user32, "SetProcessDpiAwarenessContext");
        if (setDpiContext) {
            setDpiContext(dpiAwarenessContextPerMonitorAwareV2);
        }
        FreeLibrary(user32);
    }

    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    if (shcore) {
        auto setDpi = (SetProcessDpiAwarenessFn)GetProcAddress(shcore, "SetProcessDpiAwareness");
        if (setDpi) {
            setDpi(PROCESS_PER_MONITOR_DPI_AWARE);
        }
        FreeLibrary(shcore);
    }
}

static std::string ReadFileUtf8(const std::wstring &path) {
    std::ifstream in(Utf16ToUtf8(path), std::ios::in | std::ios::binary);
    if (!in.is_open()) return "";
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static void WriteReadyFile(const std::wstring &dir) {
    std::ofstream out(Utf16ToUtf8(dir + L"\\ready"), std::ios::out | std::ios::trunc);
    if (out.is_open()) out << "1";
    std::ofstream pidOut(Utf16ToUtf8(dir + L"\\pid"), std::ios::out | std::ios::trunc);
    if (pidOut.is_open()) pidOut << GetCurrentProcessId();
}

// Retorna o primeiro arquivo de pedido encontrado em <dir>\request-*.json.
static std::pair<std::wstring, std::wstring> FindNextRequest(const std::wstring &dir) {
    std::wstring pattern = dir + L"\\request-*.json";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return { L"", L"" };
    std::wstring name = fd.cFileName;
    FindClose(hFind);
    std::wstring uuid = name;
    size_t dot = uuid.find(L'.');
    if (dot != std::wstring::npos) uuid = uuid.substr(0, dot);
    const std::wstring prefix = L"request-";
    if (uuid.rfind(prefix, 0) == 0) uuid = uuid.substr(prefix.size());
    return { dir + L"\\" + name, uuid };
}

// Despacha uma ação (código compartilhado entre o modo one-shot e o servidor).
static int DispatchAction(const std::string &jsonText, const std::wstring &resultFile) {
    const std::wstring &targetFile = resultFile;
    std::string action = GetArgValue(jsonText, "action");

    if (action == "hide-window") {
        auto hwnds = ResolveHwndList(jsonText);
        if (hwnds.empty()) {
            WriteResult(targetFile, resultError("INVALID_ARGS", "hwnd ausente"));
            return 1;
        }
        auto identities = ParseRecoveryWindows(jsonText);
        std::vector<std::string> failed;
        std::vector<HideDiagnostic> diagnostics;
        const std::wstring recoveryDir = RecoveryDirectory(GetArgValue(jsonText, "recoveryDirectory"));
        for (const auto &hs : hwnds) {
            HWND hwnd = (HWND)strtoull(hs.c_str(), nullptr, 10);
            HideDiagnostic diagnostic{};
            diagnostic.hwnd = hs;
            diagnostic.visibleBefore = hwnd && IsWindow(hwnd) ? IsWindowVisible(hwnd) : FALSE;
            if (!hwnd || !IsWindow(hwnd)) {
                diagnostic.stage = "validate-hwnd";
                diagnostic.detail = "invalid-or-destroyed-hwnd";
                failed.push_back(hs); diagnostics.push_back(diagnostic); continue;
            }
            DWORD pid = 0;
            DWORD tid = GetWindowThreadProcessId(hwnd, &pid);
            diagnostic.pid = pid;
            diagnostic.tid = tid;
            diagnostic.session = SessionId(pid);
            diagnostic.securityContext = DiagnosticSecurityContext(pid, tid);
            if (!pid || !tid) {
                diagnostic.stage = "get-window-owner";
                diagnostic.detail = "owner-pid-or-tid-unavailable";
                diagnostic.visibleAfter = IsWindowVisible(hwnd);
                failed.push_back(hs); diagnostics.push_back(diagnostic); continue;
            }
            auto identity = std::find_if(identities.begin(), identities.end(), [&](const RecoveryIdentity &item) {
                return item.hwnd == hs && item.pid == pid && item.tid == tid;
            });
            if (identity == identities.end()) {
                auto byHwnd = std::find_if(identities.begin(), identities.end(), [&](const RecoveryIdentity &item) { return item.hwnd == hs; });
                diagnostic.stage = byHwnd == identities.end() ? "validate-identity" : "identity-owner-mismatch";
                diagnostic.detail = byHwnd == identities.end() ? "identity-missing-or-hwnd-encoding-mismatch" : "pid-or-tid-changed-since-prepare";
                if (byHwnd != identities.end()) { diagnostic.expectedPid = byHwnd->pid; diagnostic.expectedTid = byHwnd->tid; }
                diagnostic.visibleAfter = IsWindowVisible(hwnd);
                failed.push_back(hs); diagnostics.push_back(diagnostic); continue;
            }
            diagnostic.expectedPid = identity->pid;
            diagnostic.expectedTid = identity->tid;
            if (recoveryDir.empty()) {
                diagnostic.stage = "resolve-journal-directory";
                diagnostic.detail = "empty-recovery-directory";
                diagnostic.visibleAfter = IsWindowVisible(hwnd);
                failed.push_back(hs); diagnostics.push_back(diagnostic); continue;
            }
            wchar_t key[32]; swprintf_s(key, L"%016llX", _strtoui64(hs.c_str(), nullptr, 10));
            std::wstring journal = recoveryDir + L"\\" + key + L".json";
            DWORD journalError = ERROR_SUCCESS;
            if (!WriteRecoveryRecord(*identity, recoveryDir, &journalError)) {
                diagnostic.stage = "persist-journal";
                diagnostic.detail = "atomic-recovery-record-write-failed";
                diagnostic.win32Error = journalError;
                diagnostic.visibleAfter = IsWindowVisible(hwnd);
                failed.push_back(hs); diagnostics.push_back(diagnostic); continue;
            }
            if (!SetPropW(hwnd, L"Edenware.SnapAway.HiddenWindow", (HANDLE)(ULONG_PTR)identity->token)) {
                diagnostic.stage = "set-recovery-marker";
                diagnostic.detail = "SetPropW-failed";
                diagnostic.win32Error = GetLastError();
                diagnostic.visibleAfter = IsWindowVisible(hwnd);
                DeleteFileW(journal.c_str()); failed.push_back(hs); diagnostics.push_back(diagnostic); continue;
            }
            const BOOL priorVisible = ShowWindow(hwnd, SW_HIDE);
            // ShowWindow retorna a visibilidade ANTERIOR, não sucesso. Checamos
            // a visibilidade real após a chamada para detectar falha.
            const ULONGLONG hideStarted = GetTickCount64();
            while (IsWindow(hwnd) && IsWindowVisible(hwnd) && GetTickCount64() - hideStarted < 500) Sleep(10);
            DWORD verifiedPid = 0;
            DWORD verifiedTid = GetWindowThreadProcessId(hwnd, &verifiedPid);
            diagnostic.pid = verifiedPid;
            diagnostic.tid = verifiedTid;
            diagnostic.visibleAfter = IsWindow(hwnd) ? IsWindowVisible(hwnd) : FALSE;
            diagnostic.detail = std::string("ShowWindow.previousVisible=") + (priorVisible ? "true" : "false");
            if (!IsWindow(hwnd) || verifiedPid != identity->pid || verifiedTid != identity->tid ||
                (ULONG_PTR)GetPropW(hwnd, L"Edenware.SnapAway.HiddenWindow") != identity->token || diagnostic.visibleAfter) {
                // Keep the durable intent if the hide partially succeeded; next
                // launch can safely restore only if PID/TID/token still match.
                if (IsWindow(hwnd) && diagnostic.visibleAfter && verifiedPid == identity->pid && verifiedTid == identity->tid &&
                    (ULONG_PTR)GetPropW(hwnd, L"Edenware.SnapAway.HiddenWindow") == identity->token) {
                    RemovePropW(hwnd, L"Edenware.SnapAway.HiddenWindow");
                    DeleteFileW(journal.c_str());
                }
                diagnostic.stage = "verify-after-hide";
                if (!IsWindow(hwnd)) diagnostic.detail += ";hwnd-destroyed";
                else if (verifiedPid != identity->pid || verifiedTid != identity->tid) diagnostic.detail += ";owner-changed";
                else if ((ULONG_PTR)GetPropW(hwnd, L"Edenware.SnapAway.HiddenWindow") != identity->token) diagnostic.detail += ";recovery-marker-mismatch";
                else diagnostic.detail += ";still-visible-after-500ms";
                failed.push_back(hs); diagnostics.push_back(diagnostic);
            }
        }
        if (!failed.empty()) {
            WriteResult(targetFile, resultHideFailed(failed, diagnostics));
            return 1;
        }
        WriteResult(targetFile, resultOk());
        return 0;
    }

    if (action == "show-window") {
        auto hwnds = ResolveHwndList(jsonText);
        if (hwnds.empty()) {
            WriteResult(targetFile, resultError("INVALID_ARGS", "hwnd ausente"));
            return 1;
        }
        const auto identities = ParseRecoveryWindows(jsonText);
        std::vector<std::string> failed;
        for (const auto &hs : hwnds) {
            HWND hwnd = (HWND)strtoull(hs.c_str(), nullptr, 10);
            if (!hwnd || !IsWindow(hwnd)) { failed.push_back(hs); continue; }
            if (!identities.empty()) {
                DWORD pid = 0;
                DWORD tid = GetWindowThreadProcessId(hwnd, &pid);
                auto identity = std::find_if(identities.begin(), identities.end(), [&](const RecoveryIdentity &item) {
                    return item.hwnd == hs;
                });
                if (identity == identities.end() || pid != identity->pid || tid != identity->tid ||
                    (ULONG_PTR)GetPropW(hwnd, L"Edenware.SnapAway.HiddenWindow") != identity->token) {
                    failed.push_back(hs);
                    continue;
                }
            }
            ShowWindow(hwnd, SW_SHOWNA);
            const ULONGLONG showStarted = GetTickCount64();
            while (IsWindow(hwnd) && !IsWindowVisible(hwnd) && GetTickCount64() - showStarted < 500) Sleep(10);
            if (!IsWindow(hwnd) || !IsWindowVisible(hwnd)) failed.push_back(hs);
        }
        if (!failed.empty()) {
            WriteResult(targetFile, resultFailedList("SHOW_FAILED", failed));
            return 1;
        }
        WriteResult(targetFile, resultOk());
        return 0;
    }

    if (action == "kill-process") {
        std::string processName = GetArgValue(jsonText, "processName");
        std::string pidStr = GetArgValue(jsonText, "pid");
        DWORD pid = 0;
        if (!pidStr.empty()) pid = (DWORD)std::stoul(pidStr);

        if (pid == 0 && processName.empty()) {
            WriteResult(targetFile, resultError("INVALID_ARGS", "pid ou processName requerido"));
            return 1;
        }

        if (pid > 0) {
            HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
            if (!hProc) {
                WriteResult(targetFile, resultError("ELEVATION_REQUIRED", "Programa precisa de direitos administrativos para terminar o processo"));
                return 1;
            }
            BOOL ok = TerminateProcess(hProc, 1);
            CloseHandle(hProc);
            if (!ok) {
                WriteResult(targetFile, resultError("KILL_FAILED", "Falha ao terminar processo"));
                return 1;
            }
            WriteResult(targetFile, resultOk());
            return 0;
        }

        // Não implementado processName kill neste helper mínimo
        WriteResult(targetFile, resultError("NOT_IMPLEMENTED", "kill by processName não implementado"));
        return 1;
    }

    if (action == "set-priority") {
        std::string pidStr = GetArgValue(jsonText, "pid");
        std::string mode = GetArgValue(jsonText, "mode");
        if (pidStr.empty() || mode.empty()) {
            WriteResult(targetFile, resultError("INVALID_ARGS", "pid e mode são necessários"));
            return 1;
        }
        DWORD pid = (DWORD)std::stoul(pidStr);
        HANDLE hProc = OpenProcess(PROCESS_SET_INFORMATION, FALSE, pid);
        if (!hProc) {
            WriteResult(targetFile, resultError("ELEVATION_REQUIRED", "Necessário elevação para priorizar processo"));
            return 1;
        }
        DWORD priority = NORMAL_PRIORITY_CLASS;
        if (mode == "high") priority = HIGH_PRIORITY_CLASS;
        else if (mode == "realtime") priority = REALTIME_PRIORITY_CLASS;
        else if (mode == "above") priority = ABOVE_NORMAL_PRIORITY_CLASS;
        else if (mode == "below") priority = BELOW_NORMAL_PRIORITY_CLASS;

        if (!SetPriorityClass(hProc, priority)) {
            WriteResult(targetFile, resultError("PRIORITY_FAILED", "Falha ao ajustar prioridade"));
            CloseHandle(hProc);
            return 1;
        }
        CloseHandle(hProc);
        WriteResult(targetFile, resultOk());
        return 0;
    }

    if (action == "set-autostart") {
        std::string enableStr = GetArgValue(jsonText, "enable");
        std::string exePath = GetArgValue(jsonText, "exePath");
        std::string args = GetArgValue(jsonText, "args");
        std::string name = GetArgValue(jsonText, "name");
        if (name.empty()) {
            // Electron names the Run value after the Application User Model ID, and its
            // getLoginItemSettings reads only that entry: any other name here would
            // write a second value the app cannot see.
            name = "Edenware.app.Snapcover";
        }
        if (enableStr.empty() || exePath.empty()) {
            WriteResult(targetFile, resultError("INVALID_ARGS", "enable e exePath são necessários"));
            return 1;
        }

        HKEY hKey;
        // Wide variants: o valor é comparado byte a byte por
        // getLoginItemSettings, e a API ANSI corromperia caminhos com acento.
        LONG result = RegCreateKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
            0,
            NULL,
            REG_OPTION_NON_VOLATILE,
            KEY_WRITE,
            NULL,
            &hKey,
            NULL);

        if (result != ERROR_SUCCESS) {
            WriteResult(targetFile, resultError("REGISTRY_ERROR", "Falha ao abrir a chave de inicialização"));
            return 1;
        }

        std::wstring wname = Utf8ToUtf16(name);

        if (enableStr == "true" || enableStr == "1") {
            std::wstring command = std::wstring(L"\"") + Utf8ToUtf16(exePath) + L"\"";
            if (!args.empty()) {
                command += L" " + Utf8ToUtf16(args);
            }
            result = RegSetValueExW(hKey, wname.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(command.c_str()), static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
            RegCloseKey(hKey);
            if (result != ERROR_SUCCESS) {
                WriteResult(targetFile, resultError("REGISTRY_ERROR", "Falha ao gravar chave de inicialização"));
                return 1;
            }
            WriteResult(targetFile, resultOk());
            return 0;
        }

        // disable
        result = RegDeleteValueW(hKey, wname.c_str());
        RegCloseKey(hKey);
        if (result != ERROR_SUCCESS && result != ERROR_FILE_NOT_FOUND) {
            WriteResult(targetFile, resultError("REGISTRY_ERROR", "Falha ao remover chave de inicialização"));
            return 1;
        }
        WriteResult(targetFile, resultOk());
        return 0;
    }

    WriteResult(targetFile, resultError("UNKNOWN_ACTION", "Ação desconhecida"));
    return 1;
}

int wmain(int argc, wchar_t *argv[]) {
    EnsureDpiAwareness();

    // --- Modo relay (instalação MSIX/AppX) ---
    // Processos empacotados têm token restrito e NÃO disparam o prompt de UAC
    // via ShellExecute('runas'). O app copia este helper para fora do pacote
    // (%LOCALAPPDATA%\SnapAway\bin) e o inicia com --relayRunas: esta cópia,
    // sem identity de pacote, pede a própria elevação aqui. Se aprovado, a
    // instância elevada (iniciada pelo UAC) processa a ação real.
    for (int i = 1; i < argc; i++) {
        if (wcscmp(argv[i], L"--relayRunas") == 0) {
            std::wstring relayStatus;
            std::vector<std::wstring> relayArgs;
            for (int j = 1; j < argc; j++) {
                if (wcscmp(argv[j], L"--relayRunas") == 0) continue;
                if (wcscmp(argv[j], L"--relayStatus") == 0 && j + 1 < argc) {
                    relayStatus = argv[++j];
                    continue;
                }
                relayArgs.push_back(argv[j]);
            }

            // Monta a linha de comando (com aspas quando necessário) para passar
            // ao ShellExecuteW como lpParameters.
            std::wstring cmdline;
            for (size_t j = 0; j < relayArgs.size(); j++) {
                const std::wstring &arg = relayArgs[j];
                const bool needQuote = arg.empty()
                    || arg.find(L' ') != std::wstring::npos
                    || arg.find(L'\t') != std::wstring::npos;
                if (j > 0) cmdline += L' ';
                if (needQuote) {
                    cmdline += L'"';
                    for (wchar_t c : arg) {
                        if (c == L'"') cmdline += L"\\\"";
                        else cmdline += c;
                    }
                    cmdline += L'"';
                } else {
                    cmdline += arg;
                }
            }

            wchar_t exePath[MAX_PATH] = { 0 };
            GetModuleFileNameW(NULL, exePath, MAX_PATH);

            // Bloqueia até o usuário responder ao UAC; depois gravamos o status
            // para o app saber se a elevação foi aprovada ou negada.
            HINSTANCE h = ShellExecuteW(NULL, L"runas", exePath, cmdline.c_str(), NULL, SW_HIDE);
            const bool ok = ((INT_PTR)h) > 32;
            if (!relayStatus.empty()) {
                if (ok) WriteResult(relayStatus, "{\"ok\":true}");
                else WriteResult(relayStatus, "{\"ok\":false,\"message\":\"Elevação negada ou falhou\"}");
            }
            return ok ? 0 : 1;
        }
    }

    std::wstring targetFile;
    std::wstring payloadBase64;
    std::wstring serverDir;

    for (int i = 1; i < argc; i++) {
        std::wstring key = argv[i];
        if (key == L"--payloadBase64" && i + 1 < argc) {
            payloadBase64 = argv[++i];
        } else if (key == L"--resultFile" && i + 1 < argc) {
            targetFile = argv[++i];
        } else if (key == L"--server" && i + 1 < argc) {
            serverDir = argv[++i];
        }
    }

    // Modo servidor: sobe elevado UMA vez por sessão e processa pedidos
    // (request-<uuid>.json) gravando respostas (result-<uuid>.json), evitando
    // um prompt de UAC a cada F6. Sai ao receber action "quit" ou por idle.
    if (!serverDir.empty()) {
        WriteReadyFile(serverDir);
        DWORD idleStart = GetTickCount();
        const DWORD IDLE_TIMEOUT_MS = 10 * 60 * 1000; // 10 min sem pedidos
        for (;;) {
            auto req = FindNextRequest(serverDir);
            if (req.first.empty()) {
                if (GetTickCount() - idleStart > IDLE_TIMEOUT_MS) {
                    // Sai por idle; remove o marcador ready para o cliente
                    // saber que precisa subir um novo servidor.
                    DeleteFileW((serverDir + L"\\ready").c_str());
                    return 0;
                }
                Sleep(100);
                continue;
            }
            idleStart = GetTickCount();
            std::wstring resultFile = serverDir + L"\\result-" + req.second + L".json";
            auto jsonText = ReadFileUtf8(req.first);
            DeleteFileW(req.first.c_str());
            if (GetArgValue(jsonText, "action") == "quit") {
                WriteResult(resultFile, resultOk());
                DeleteFileW((serverDir + L"\\ready").c_str());
                return 0;
            }
            DispatchAction(jsonText, resultFile);
        }
    }

    if (payloadBase64.empty() || targetFile.empty()) {
        if (!targetFile.empty()) {
            WriteResult(targetFile, resultError("INVALID_ARGS", "Argumentos inválidos"));
        }
        return 1;
    }

    auto jsonText = Base64Decode(Utf16ToUtf8(payloadBase64));
    return DispatchAction(jsonText, targetFile);
}
