#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <string>
#include <sstream>
#include <vector>
#include <thread>
#include <set>
#include <algorithm>
#include <commctrl.h>

// Minimal Win32 GUI that invokes yt2mp4 CLI

static const wchar_t kClassName[] = L"yt2mp4_gui_window";

struct AppState {
    HWND hUrlEdit{};
    HWND hQualityCombo{};
    HWND hDirEdit{};
    HWND hBrowseBtn{};
    HWND hFetchBtn{};
    HWND hStartBtn{};
    HWND hProgress{};
    HWND hList{};
    HWND hShowLog{};
    HWND hStatus{};
    HWND hLog{};
};

// Forward declarations
static void FetchQualities(HWND hwnd, AppState *state);
static void EnsureQualitySelectedOrFetch(HWND hwnd, AppState *state, std::wstring &selectedQ);

static void AppendLog(HWND hEdit, const std::wstring &text) {
    int len = GetWindowTextLengthW(hEdit);
    SendMessageW(hEdit, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    SendMessageW(hEdit, EM_REPLACESEL, FALSE, (LPARAM)text.c_str());
}

static std::wstring Quote(const std::wstring &s) {
    std::wstring out = L"\"";
    for (wchar_t c : s) {
        if (c == L'"') out += L"\\\""; else out += c;
    }
    out += L"\"";
    return out;
}

static bool IsChecked(HWND h) {
    return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

static void RunDownload(HWND hwnd, AppState *state) {
    wchar_t url[2048] = {0};
    wchar_t q[32] = {0};
    wchar_t dir[1024] = {0};
    GetWindowTextW(state->hUrlEdit, url, 2048);
    // Ensure a quality is selected; if not, auto-fetch & select highest
    std::wstring qSel;
    EnsureQualitySelectedOrFetch(hwnd, state, qSel);
    if (!qSel.empty()) wcscpy_s(q, qSel.c_str());
    GetWindowTextW(state->hDirEdit, dir, 1024);

    std::wstring urlW(url), qW(q), dirW(dir);
    if (urlW.empty()) {
        MessageBoxW(hwnd, L"URL을 입력하세요.", L"yt2mp4", MB_ICONWARNING);
        return;
    }

    std::wstringstream cmd;
    cmd << L"\"" << L"yt2mp4" << L"\" " << Quote(urlW);
    if (!dirW.empty()) {
        cmd << L" --dir " << Quote(dirW);
    }
    if (!qW.empty()) {
        cmd << L" --quality " << Quote(qW);
    }

    if (IsChecked(state->hShowLog)) {
        AppendLog(state->hLog, L"[exec] " + cmd.str() + L"\r\n");
    }

    STARTUPINFOW si{}; si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    SECURITY_ATTRIBUTES sa{}; sa.nLength = sizeof(sa); sa.bInheritHandle = TRUE;

    HANDLE hRead{}, hWrite{};
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) {
        MessageBoxW(hwnd, L"파이프 생성 실패", L"yt2mp4", MB_ICONERROR);
        return;
    }
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);
    si.hStdOutput = hWrite;
    si.hStdError  = hWrite;

    PROCESS_INFORMATION pi{};
    std::wstring cmdLine = cmd.str();
    BOOL ok = CreateProcessW(NULL, cmdLine.data(), NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(hWrite);
    if (!ok) {
        AppendLog(state->hLog, L"실행 실패\r\n");
        CloseHandle(hRead);
        return;
    }

    // Read output, parse progress lines (requires --newline in CLI side)
    CHAR abuf[1024]; DWORD readBytes; std::string linebuf;
    std::wstring titleShown; int lastPct = 0; std::wstring lastSpeed; std::wstring lastEta;
    while (ReadFile(hRead, abuf, sizeof(abuf), &readBytes, NULL) && readBytes > 0) {
        linebuf.append(abuf, abuf + readBytes);
        size_t pos;
        while ((pos = linebuf.find('\n')) != std::string::npos) {
            std::string line = linebuf.substr(0, pos);
            linebuf.erase(0, pos + 1);
            // Echo to log
            int wlen = MultiByteToWideChar(CP_UTF8, 0, line.c_str(), -1, NULL, 0);
            if (wlen > 1) {
                std::wstring w(wlen-1, L'\0');
                MultiByteToWideChar(CP_UTF8, 0, line.c_str(), -1, w.data(), wlen);
                if (IsChecked(state->hShowLog)) {
                    AppendLog(state->hLog, w + L"\r\n");
                }
                // Track destination line to show title
                const std::wstring destTag = L"Destination: ";
                size_t dpos = w.find(destTag);
                if (dpos != std::wstring::npos) {
                    titleShown = w.substr(dpos + destTag.size());
                    SetWindowTextW(state->hStatus, titleShown.c_str());
                }
            }
            // Parse progress like: [download]  42.3% of ... at 2.00MiB/s ETA 00:05
            size_t p1 = line.find("[download]");
            size_t p2 = line.find('%');
            if (p1 != std::string::npos && p2 != std::string::npos && p2 > p1) {
                // backtrack digits and dot
                size_t k = p2;
                while (k > p1 && (isdigit((unsigned char)line[k-1]) || line[k-1] == '.' || line[k-1] == ' ')) --k;
                std::string num = line.substr(k, p2 - k);
                try {
                    double val = std::stod(num);
                    int pct = (int)(val + 0.5);
                    lastPct = pct;
                    SendMessageW(state->hProgress, PBM_SETPOS, pct, 0);
                } catch (...) {
                }
                // speed (after " at ")
                size_t atPos = line.find(" at ", p2);
                if (atPos != std::string::npos) {
                    size_t end = line.find(' ', atPos + 4);
                    if (end == std::string::npos) end = line.size();
                    std::string sp = line.substr(atPos + 4, end - (atPos + 4));
                    int wlen2 = MultiByteToWideChar(CP_UTF8, 0, sp.c_str(), -1, NULL, 0);
                    if (wlen2 > 1) { lastSpeed.assign(wlen2-1, L'\0'); MultiByteToWideChar(CP_UTF8, 0, sp.c_str(), -1, lastSpeed.data(), wlen2); }
                }
                // ETA (after " ETA ")
                size_t etaPos = line.find(" ETA ", p2);
                if (etaPos != std::string::npos) {
                    size_t end = line.find(' ', etaPos + 5);
                    if (end == std::string::npos) end = line.size();
                    std::string et = line.substr(etaPos + 5, end - (etaPos + 5));
                    int wlen3 = MultiByteToWideChar(CP_UTF8, 0, et.c_str(), -1, NULL, 0);
                    if (wlen3 > 1) { lastEta.assign(wlen3-1, L'\0'); MultiByteToWideChar(CP_UTF8, 0, et.c_str(), -1, lastEta.data(), wlen3); }
                }
                // Update concise status text
                std::wstringstream status;
                if (!titleShown.empty()) status << titleShown << L" — ";
                status << lastPct << L"%";
                if (!lastSpeed.empty()) status << L" • " << lastSpeed;
                if (!lastEta.empty()) status << L" • ETA " << lastEta;
                SetWindowTextW(state->hStatus, status.str().c_str());
            }
        }
    }
    CloseHandle(hRead);
    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    // Add to list
    int idx = (int)SendMessageW(state->hList, LB_ADDSTRING, 0, (LPARAM)(titleShown.empty() ? urlW.c_str() : titleShown.c_str()));
    SendMessageW(state->hList, LB_SETITEMDATA, idx, (LPARAM)1);
    SendMessageW(state->hProgress, PBM_SETPOS, 0, 0);
    if (IsChecked(state->hShowLog)) {
        AppendLog(state->hLog, L"\r\nDone.\r\n");
    }
    SetWindowTextW(state->hStatus, L"Done");
}

static void OnBrowseDir(HWND hwnd, HWND hEdit) {
    BROWSEINFOW bi{};
    bi.hwndOwner = hwnd;
    bi.lpszTitle = L"저장 폴더 선택";
    bi.ulFlags = BIF_NEWDIALOGSTYLE | BIF_RETURNONLYFSDIRS | BIF_EDITBOX;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        wchar_t path[MAX_PATH];
        if (SHGetPathFromIDListW(pidl, path)) {
            SetWindowTextW(hEdit, path);
        }
        CoTaskMemFree(pidl);
    }
}

static std::string ExecCaptureUTF8(const std::wstring &cmdLine) {
    STARTUPINFOW si{}; si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    SECURITY_ATTRIBUTES sa{}; sa.nLength = sizeof(sa); sa.bInheritHandle = TRUE;

    HANDLE hRead{}, hWrite{};
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) return {};
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);
    si.hStdOutput = hWrite;
    si.hStdError  = hWrite;

    PROCESS_INFORMATION pi{};
    std::wstring cmd = cmdLine;
    BOOL ok = CreateProcessW(NULL, cmd.data(), NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(hWrite);
    std::string out;
    if (!ok) { CloseHandle(hRead); return {}; }
    CHAR buf[2048]; DWORD n;
    while (ReadFile(hRead, buf, sizeof(buf), &n, NULL) && n > 0) {
        out.append(buf, buf + n);
    }
    CloseHandle(hRead);
    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return out;
}

static void FetchQualities(HWND hwnd, AppState *state) {
    wchar_t url[2048] = {0};
    GetWindowTextW(state->hUrlEdit, url, 2048);
    std::wstring urlW(url);
    if (urlW.empty()) {
        MessageBoxW(hwnd, L"URL을 먼저 입력하세요.", L"yt2mp4", MB_ICONWARNING);
        return;
    }
    AppendLog(state->hLog, L"[exec] yt-dlp -F " + Quote(urlW) + L"\r\n");
    std::wstring cmd = L"yt-dlp -F " + Quote(urlW);
    std::string out = ExecCaptureUTF8(cmd);

    // Parse heights
    std::set<int> heights;
    std::string line;
    for (size_t i = 0, j; i < out.size(); i = j + 1) {
        j = out.find('\n', i);
        if (j == std::string::npos) j = out.size();
        line.assign(out.begin() + i, out.begin() + j);
        // Find patterns like 1920x1080 or 1080p
        int h = -1;
        // 1920x1080
        for (size_t k = 0; k < line.size(); ++k) {
            if (isdigit((unsigned char)line[k])) {
                int a = 0; size_t k2 = k;
                while (k2 < line.size() && isdigit((unsigned char)line[k2])) { a = a*10 + (line[k2]-'0'); ++k2; }
                if (k2 < line.size() && line[k2] == 'x') {
                    ++k2; int b = 0; size_t k3 = k2; bool any=false;
                    while (k3 < line.size() && isdigit((unsigned char)line[k3])) { b = b*10 + (line[k3]-'0'); ++k3; any=true; }
                    if (any) { h = b; break; }
                }
            }
        }
        // 1080p
        if (h <= 0) {
            for (size_t k = 0; k + 1 < line.size(); ++k) {
                if (isdigit((unsigned char)line[k])) {
                    int val = 0; size_t k2 = k; bool any=false;
                    while (k2 < line.size() && isdigit((unsigned char)line[k2])) { val = val*10 + (line[k2]-'0'); ++k2; any=true; }
                    if (any && k2 < line.size() && (line[k2] == 'p' || line[k2] == 'P')) { h = val; break; }
                }
            }
        }
        if (h > 0 && h <= 4320) heights.insert(h);
    }

    // Populate combo
    SendMessageW(state->hQualityCombo, CB_RESETCONTENT, 0, 0);
    if (heights.empty()) {
        AppendLog(state->hLog, L"품질 정보를 찾지 못했습니다.\r\n");
        return;
    }
    for (int val : heights) {
        std::wstringstream ws; ws << val;
        SendMessageW(state->hQualityCombo, CB_ADDSTRING, 0, (LPARAM)ws.str().c_str());
    }
    // Select highest (last since set is ascending)
    int count = (int)SendMessageW(state->hQualityCombo, CB_GETCOUNT, 0, 0);
    if (count > 0) SendMessageW(state->hQualityCombo, CB_SETCURSEL, count - 1, 0);
}

static void EnsureQualitySelectedOrFetch(HWND hwnd, AppState *state, std::wstring &selectedQ) {
    // Try read selection
    wchar_t q[32] = {0};
    int sel = (int)SendMessageW(state->hQualityCombo, CB_GETCURSEL, 0, 0);
    if (sel != CB_ERR) {
        SendMessageW(state->hQualityCombo, CB_GETLBTEXT, sel, (LPARAM)q);
    }
    if (q[0] != 0) { selectedQ = q; return; }

    // Otherwise fetch now
    FetchQualities(hwnd, state);
    sel = (int)SendMessageW(state->hQualityCombo, CB_GETCURSEL, 0, 0);
    if (sel != CB_ERR) {
        SendMessageW(state->hQualityCombo, CB_GETLBTEXT, sel, (LPARAM)q);
        if (q[0] != 0) selectedQ = q;
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    static AppState state;
    switch (msg) {
    case WM_CREATE: {
        CreateWindowW(L"STATIC", L"YouTube URL:", WS_VISIBLE|WS_CHILD, 10,10,100,20, hwnd, NULL, NULL, NULL);
        state.hUrlEdit = CreateWindowW(L"EDIT", L"", WS_VISIBLE|WS_CHILD|WS_BORDER|ES_AUTOHSCROLL, 120,10,460,22, hwnd, NULL, NULL, NULL);
        state.hFetchBtn = CreateWindowW(L"BUTTON", L"Fetch", WS_VISIBLE|WS_CHILD, 510,40,70,22, hwnd, (HMENU)3, NULL, NULL);

        CreateWindowW(L"STATIC", L"Quality:", WS_VISIBLE|WS_CHILD, 10,40,100,20, hwnd, NULL, NULL, NULL);
        state.hQualityCombo = CreateWindowW(L"COMBOBOX", L"", WS_VISIBLE|WS_CHILD|WS_BORDER|CBS_DROPDOWNLIST|WS_VSCROLL, 120,40,380,200, hwnd, NULL, NULL, NULL);

        CreateWindowW(L"STATIC", L"Save Dir:", WS_VISIBLE|WS_CHILD, 10,70,100,20, hwnd, NULL, NULL, NULL);
        state.hDirEdit = CreateWindowW(L"EDIT", L"C:\\grim\\ytVidoes", WS_VISIBLE|WS_CHILD|WS_BORDER|ES_AUTOHSCROLL, 120,70,380,22, hwnd, NULL, NULL, NULL);
        state.hBrowseBtn = CreateWindowW(L"BUTTON", L"Browse...", WS_VISIBLE|WS_CHILD, 510,70,70,22, hwnd, (HMENU)1, NULL, NULL);

        state.hStartBtn = CreateWindowW(L"BUTTON", L"Start", WS_VISIBLE|WS_CHILD, 10,100,80,24, hwnd, (HMENU)2, NULL, NULL);
        INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_PROGRESS_CLASS };
        InitCommonControlsEx(&icc);
        state.hProgress = CreateWindowW(PROGRESS_CLASSW, L"", WS_VISIBLE|WS_CHILD, 100,100,200,22, hwnd, NULL, NULL, NULL);
        state.hStatus = CreateWindowW(L"STATIC", L"", WS_VISIBLE|WS_CHILD, 310,100,270,22, hwnd, NULL, NULL, NULL);
        state.hList = CreateWindowW(L"LISTBOX", L"", WS_VISIBLE|WS_CHILD|WS_BORDER|LBS_EXTENDEDSEL|WS_VSCROLL, 320,130,260,60, hwnd, NULL, NULL, NULL);
        state.hShowLog = CreateWindowW(L"BUTTON", L"Show log", WS_VISIBLE|WS_CHILD|BS_AUTOCHECKBOX, 10,160,90,20, hwnd, (HMENU)4, NULL, NULL);
        SendMessageW(state.hShowLog, BM_SETCHECK, BST_UNCHECKED, 0);

        state.hLog = CreateWindowW(L"EDIT", L"", WS_CHILD|WS_BORDER|ES_MULTILINE|ES_AUTOVSCROLL|ES_READONLY|WS_VSCROLL, 10,190,570,200, hwnd, NULL, NULL, NULL);
        break; }
    case WM_COMMAND:
        if (LOWORD(wParam) == 1) {
            OnBrowseDir(hwnd, state.hDirEdit);
        } else if (LOWORD(wParam) == 2) {
            std::thread(RunDownload, hwnd, &state).detach();
        } else if (LOWORD(wParam) == 3) {
            std::thread(FetchQualities, hwnd, &state).detach();
        } else if (LOWORD(wParam) == 4) {
            ShowWindow(state.hLog, IsChecked(state.hShowLog) ? SW_SHOW : SW_HIDE);
        }
        break;
    case WM_SIZE: {
        RECT rc; GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left; int h = rc.bottom - rc.top;
        MoveWindow(state.hUrlEdit, 120,10, w-130, 22, TRUE);
        MoveWindow(state.hQualityCombo, 120,40, w-210, 200, TRUE);
        MoveWindow(state.hFetchBtn, w-80,40,70,22, TRUE);
        MoveWindow(state.hDirEdit, 120,70, w-200, 22, TRUE);
        MoveWindow(state.hBrowseBtn, w-80,70,70,22, TRUE);
        MoveWindow(state.hProgress, 100,100, 200,22, TRUE);
        MoveWindow(state.hStatus, 310,100, w-320,22, TRUE);
        MoveWindow(state.hList, 320,130, w-330, 60, TRUE);
        MoveWindow(state.hLog, 10,190, w-20, h-200, TRUE);
        ShowWindow(state.hLog, IsChecked(state.hShowLog) ? SW_SHOW : SW_HIDE);
        break; }
    case WM_DESTROY:
        PostQuitMessage(0);
        break;
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return 0;
}

int APIENTRY wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = kClassName;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW+1);
    if (!RegisterClassExW(&wc)) return 0;

    HWND hwnd = CreateWindowExW(0, kClassName, L"yt2mp4 (GUI)", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 600, 450, NULL, NULL, hInst, NULL);
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}


