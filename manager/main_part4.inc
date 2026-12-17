LRESULT CALLBACK PageProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_COMMAND:
        case WM_NOTIFY:
        case WM_DRAWITEM:
            return g_main ? SendMessageW(g_main, msg, wp, lp) : 0;
        case WM_ERASEBKGND: {
            // Background, cards and the status dot are all painted here so that owner-drawn
            // buttons can ask their parent for the right backdrop (DrawThemeParentBackground).
            HDC dc = reinterpret_cast<HDC>(wp);
            RECT rc{}; GetClientRect(hwnd, &rc);
            FillRect(dc, &rc, g_brBg);
            int idx = PageIndex(hwnd);
            if (idx >= 0) for (const RECT& c : g_cards[idx]) DrawCard(dc, c);
            if (idx == 0) DrawStatusDot(dc);
            return 1;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            HDC dc = reinterpret_cast<HDC>(wp);
            HWND ctl = reinterpret_cast<HWND>(lp);
            bool onCard = true;
            COLORREF col = kText;
            auto it = g_labels.find(ctl);
            if (it != g_labels.end()) {
                onCard = it->second.onCard;
                if (it->second.kind == LabelKind::Muted) col = kMuted;
            }
            SetTextColor(dc, col);
            SetBkColor(dc, onCard ? kCard : kBg);
            return reinterpret_cast<LRESULT>(onCard ? g_brCard : g_brBg);
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

HWND CreatePage(HWND parent) {
    return CreateWindowW(L"PSDExplorerPage", L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                         S(kSidebarW), 0, S(kContentW), S(kWindowH), parent, nullptr, nullptr, nullptr);
}

void PageHeader(int page, const wchar_t* title, const wchar_t* subtitle) {
    MakeLabel(g_pages[page], title, 32, 26, 700, 38, LabelKind::Title);
    MakeLabel(g_pages[page], subtitle, 32, 68, 746, 24, LabelKind::Muted);
}

void CreatePages(HWND hwnd) {
    const wchar_t* navText[] = {L"Inicio", L"Precargar carpeta", L"Caché de miniaturas", L"Diagnóstico"};
    for (int i = 0; i < 4; ++i)
        g_nav[i] = MakeButton(hwnd, navText[i], ID_NAV0 + i, 12, 108 + i * 46, kSidebarW - 24, 40, BtnKind::Nav);
    for (auto& page : g_pages) page = CreatePage(hwnd);

    // ---- Inicio ----
    PageHeader(0, L"Inicio", L"Miniaturas y vista previa de PSD, PSB y fotos RAW en el Explorador de Windows.");
    AddCard(0, 32, 112, 746, 196);
    g_statusDot = Scaled(56, 138, 18, 18);
    g_statusTitle = MakeLabel(g_pages[0], L"", 88, 130, 660, 32, LabelKind::Big, true);
    g_homeStatus = MakeLabel(g_pages[0], L"", 56, 176, 698, 112, LabelKind::Normal, true);
    MakeButton(g_pages[0], L"Instalar / reparar", ID_INSTALL, 32, 330, 200, 44, BtnKind::Primary);
    MakeButton(g_pages[0], L"Verificar", ID_VERIFY, 246, 330, 140, 44);
    MakeButton(g_pages[0], L"Reiniciar Explorer", ID_RESTART, 400, 330, 190, 44);
    MakeButton(g_pages[0], L"Desinstalar", ID_UNINSTALL, 604, 330, 174, 44, BtnKind::Danger);
    AddCard(0, 32, 402, 746, 104);
    MakeLabel(g_pages[0], L"Consejo", 56, 418, 300, 24, LabelKind::Section, true);
    MakeLabel(g_pages[0], L"Si un PSD o PSB sigue mostrando el icono de Photoshop, ve a Diagnóstico y analiza ese archivo: "
                          L"ahí ves si trae vista previa incrustada y qué compresión usa.",
              56, 446, 698, 52, LabelKind::Muted, true);

    // ---- Precargar carpeta ----
    PageHeader(1, L"Precargar carpeta", L"Pide las miniaturas a Windows una por una para llenar la caché y ves el avance real.");
    AddCard(1, 32, 112, 746, 140);
    g_folderEdit = MakeField(g_pages[1], 56, 134, 536, 32, ID_FOLDER_EDIT, ES_AUTOHSCROLL | ES_READONLY, WS_EX_CLIENTEDGE);
    MakeButton(g_pages[1], L"Elegir carpeta…", ID_FOLDER_PICK, 606, 132, 148, 36);
    g_recursive = CreateWindowW(L"BUTTON", L"Incluir subcarpetas", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                S(56), S(192), S(190), S(28), g_pages[1], reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_RECURSIVE)), nullptr, nullptr);
    SendMessageW(g_recursive, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
    SendMessageW(g_recursive, BM_SETCHECK, BST_CHECKED, 0);
    MakeLabel(g_pages[1], L"Tamaño:", 262, 196, 64, 24, LabelKind::Normal, true);
    g_sizeCombo = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                                S(328), S(191), S(104), S(200), g_pages[1], reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SIZE_COMBO)), nullptr, nullptr);
    SendMessageW(g_sizeCombo, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
    SendMessageW(g_sizeCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"256 px"));
    SendMessageW(g_sizeCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"512 px"));
    SendMessageW(g_sizeCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"1024 px"));
    SendMessageW(g_sizeCombo, CB_SETCURSEL, 1, 0);
    g_generate = MakeButton(g_pages[1], L"Generar", ID_GENERATE, 530, 186, 130, 38, BtnKind::Primary);
    g_cancelBtn = MakeButton(g_pages[1], L"Cancelar", ID_CANCEL, 670, 186, 84, 38);
    EnableWindow(g_cancelBtn, FALSE);

    AddCard(1, 32, 272, 746, 392);
    g_progress = CreateWindowExW(0, PROGRESS_CLASSW, L"", WS_CHILD | WS_VISIBLE,
                                 S(56), S(296), S(698), S(10), g_pages[1], reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_PROGRESS)), nullptr, nullptr);
    SetWindowTheme(g_progress, L"", L"");
    SendMessageW(g_progress, PBM_SETBARCOLOR, 0, kAccent);
    SendMessageW(g_progress, PBM_SETBKCOLOR, 0, kBorder);
    SendMessageW(g_progress, PBM_SETRANGE32, 0, 100);
    g_progressText = MakeLabel(g_pages[1], L"Listo para empezar.", 56, 316, 698, 24, LabelKind::Muted, true);
    g_log = CreateWindowExW(0, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOINTEGRALHEIGHT | LBS_NOSEL,
                            S(56), S(348), S(698), S(262), g_pages[1], reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_LOG)), nullptr, nullptr);
    SendMessageW(g_log, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontMono), TRUE);
    SetWindowTheme(g_log, L"Explorer", nullptr);
    MakeLabel(g_pages[1], L"OK = Windows obtuvo la miniatura. ERROR = no pudo; revisa ese archivo en Diagnóstico.",
              56, 620, 698, 36, LabelKind::Muted, true);

    // ---- Caché ----
    PageHeader(2, L"Caché de miniaturas", L"PSD Explorer entrega las imágenes; Windows las guarda en su propia caché compartida.");
    AddCard(2, 32, 112, 746, 236);
    g_cacheInfo = MakeField(g_pages[2], 56, 132, 698, 196, ID_CACHE_INFO, ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, 0);
    MakeButton(g_pages[2], L"Actualizar tamaño", ID_CACHE_REFRESH, 32, 372, 190, 44);
    MakeButton(g_pages[2], L"Limpiar caché de Windows", ID_CACHE_CLEAR, 236, 372, 260, 44, BtnKind::Danger);
    AddCard(2, 32, 442, 746, 110);
    MakeLabel(g_pages[2], L"Antes de limpiar", 56, 458, 300, 24, LabelKind::Section, true);
    MakeLabel(g_pages[2], L"Limpiar no desinstala PSD Explorer, pero sí borra las miniaturas de todos los formatos, "
                          L"porque Windows usa las mismas bases de datos para todo el Explorador.",
              56, 486, 698, 56, LabelKind::Muted, true);

    // ---- Diagnóstico ----
    PageHeader(3, L"Diagnóstico", L"Revisa un archivo: cabecera, vista previa incrustada, modo de color y compresión.");
    AddCard(3, 32, 112, 746, 72);
    g_fileEdit = MakeField(g_pages[3], 56, 130, 536, 32, ID_FILE_EDIT, ES_AUTOHSCROLL | ES_READONLY, WS_EX_CLIENTEDGE);
    MakeButton(g_pages[3], L"Elegir archivo…", ID_FILE_PICK, 606, 128, 148, 36);
    MakeButton(g_pages[3], L"Analizar", ID_INSPECT, 32, 202, 140, 42, BtnKind::Primary);
    MakeButton(g_pages[3], L"Probar miniatura", ID_TEST_THUMB, 186, 202, 190, 42);
    AddCard(3, 32, 264, 746, 400);
    g_inspectText = MakeField(g_pages[3], 56, 284, 698, 360, ID_INSPECT_TEXT, ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, 0,
                              L"Elige un PSD, PSB o RAW para analizarlo.");
    SendMessageW(g_inspectText, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontMono), TRUE);

    for (int i = 1; i < 4; ++i) ShowWindow(g_pages[i], SW_HIDE);
    ShowWindow(g_pages[0], SW_SHOW);
    UpdateHomeStatus(); UpdateCacheInfo();
}

void SwitchPage(int index) {
    if (index < 0 || index > 3) return;
    g_navSel = index;
    for (int i = 0; i < 4; ++i) { ShowWindow(g_pages[i], i == index ? SW_SHOW : SW_HIDE); InvalidateRect(g_nav[i], nullptr, FALSE); }
    if (index == 2) UpdateCacheInfo();
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: CreatePages(hwnd); AddTrayIcon(); return 0;
        case WM_ERASEBKGND: {
            HDC dc = reinterpret_cast<HDC>(wp);
            RECT rc{}; GetClientRect(hwnd, &rc);
            FillRect(dc, &rc, g_brBg);
            DrawSidebar(dc, rc);
            return 1;
        }
        case WM_DRAWITEM:
            if (wp != 0) { DrawOwnerButton(reinterpret_cast<const DRAWITEMSTRUCT*>(lp)); return TRUE; }
            break;
        case WM_TRAYICON:
            if (LOWORD(lp) == WM_LBUTTONDBLCLK || LOWORD(lp) == NIN_SELECT) {
                ShowWindow(hwnd, SW_RESTORE);
                SetForegroundWindow(hwnd);
                return 0;
            }
            break;
        case WM_COMMAND:
            if (LOWORD(wp) >= ID_NAV0 && LOWORD(wp) < ID_NAV0 + 4) { SwitchPage(LOWORD(wp) - ID_NAV0); return 0; }
            switch (LOWORD(wp)) {
                case ID_INSTALL: {
                    std::wstring err;
                    HCURSOR old = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
                    bool ok = InstallIntegration(err);
                    SetCursor(old);
                    UpdateHomeStatus();
                    if (ok) {
                        if (MessageBoxW(hwnd,
                                L"Listo, quedó instalado.\n\nPara que Windows empiece a usar la versión nueva hay que reiniciar el Explorador "
                                L"(se cierran las ventanas de carpetas un momento). ¿Lo reinicio ahora?",
                                kAppName, MB_ICONINFORMATION | MB_YESNO) == IDYES) {
                            RestartExplorer(hwnd, false);
                            UpdateHomeStatus();
                        }
                    } else {
                        MessageBoxW(hwnd, err.c_str(), kAppName, MB_ICONERROR);
                    }
                    return 0;
                }
                case ID_UNINSTALL: {
                    if (MessageBoxW(hwnd, L"¿Quito la integración de PSD, PSB y RAW para este usuario?", kAppName, MB_ICONQUESTION | MB_YESNO) == IDYES) {
                        std::wstring err;
                        if (!UninstallIntegration(err) && !err.empty()) MessageBoxW(hwnd, err.c_str(), kAppName, MB_ICONERROR);
                        UpdateHomeStatus();
                    }
                    return 0;
                }
                case ID_VERIFY: {
                    std::wstring report = VerifyIntegrationReport();
                    MessageBoxW(hwnd, report.c_str(), kAppName, MB_ICONINFORMATION);
                    UpdateHomeStatus();
                    return 0;
                }
                case ID_RESTART: RestartExplorer(hwnd); return 0;
                case ID_FOLDER_PICK: {
                    std::wstring p = PickFolder(hwnd); if (!p.empty()) SetWindowTextW(g_folderEdit, p.c_str()); return 0;
                }
                case ID_GENERATE: StartPrewarm(); return 0;
                case ID_CANCEL: g_cancel = true; SetWindowTextW(g_progressText, L"Cancelando después del archivo actual…"); return 0;
                case ID_CACHE_REFRESH: UpdateCacheInfo(); return 0;
                case ID_CACHE_CLEAR: {
                    std::wstring report; if (ClearThumbnailCache(hwnd, report)) MessageBoxW(hwnd, report.c_str(), kAppName, MB_ICONINFORMATION); return 0;
                }
                case ID_FILE_PICK: {
                    std::wstring p = PickPsdFile(hwnd); if (!p.empty()) { SetWindowTextW(g_fileEdit, p.c_str()); InspectSelectedFile(); } return 0;
                }
                case ID_INSPECT: InspectSelectedFile(); return 0;
                case ID_TEST_THUMB: {
                    wchar_t p[32768]{}; GetWindowTextW(g_fileEdit, p, static_cast<int>(std::size(p)));
                    if (!FileExists(p)) { MessageBoxW(hwnd, L"Primero elige un archivo.", kAppName, MB_ICONINFORMATION); return 0; }
                    HRESULT comHr = VerifyComActivation();
                    HRESULT directHr = RequestProviderThumbnailDirect(p, 512);
                    HRESULT shellHr = RequestShellThumbnail(p, 512);
                    std::wostringstream os;
                    os << L"Activación COM: " << (SUCCEEDED(comHr) ? L"OK" : L"ERROR") << L" (" << HexHr(comHr) << L")\r\n"
                       << L"Proveedor directo: " << (SUCCEEDED(directHr) ? L"OK" : L"ERROR") << L" (" << HexHr(directHr) << L")\r\n"
                       << L"Explorer / caché: " << (SUCCEEDED(shellHr) ? L"OK" : L"ERROR") << L" (" << HexHr(shellHr) << L")\r\n\r\n";
                    if (comHr == REGDB_E_CLASSNOTREG)
                        os << L"Windows no tiene registrada la clase COM. El archivo se puede leer, pero el Explorador no va a poder usar el proveedor. Pulsa Instalar / reparar.";
                    else if (SUCCEEDED(directHr) && FAILED(shellHr))
                        os << L"El proveedor sí genera la miniatura directo; el problema está en la asociación de archivos o en la caché del Explorador.";
                    else if (FAILED(directHr))
                        os << L"El proveedor carga, pero no pudo producir la miniatura de este archivo.";
                    else
                        os << L"Todo el camino funciona.";
                    MessageBoxW(hwnd, os.str().c_str(), kAppName, SUCCEEDED(shellHr) ? MB_ICONINFORMATION : MB_ICONWARNING); return 0;
                }
            }
            break;
        case WM_APP_TOTAL: {
            size_t total = static_cast<size_t>(wp);
            g_totalFiles = total;
            SendMessageW(g_progress, PBM_SETRANGE32, 0, static_cast<LPARAM>(std::max<size_t>(1, total)));
            std::wstring s = total ? (L"Encontré " + std::to_wstring(total) + L" archivos. Generando…") : L"No encontré archivos PSD, PSB ni RAW.";
            SetWindowTextW(g_progressText, s.c_str()); return 0;
        }
        case WM_APP_PROGRESS_ITEM: {
            size_t done = static_cast<size_t>(wp);
            auto* p = reinterpret_cast<ProgressPayload*>(lp);
            SendMessageW(g_progress, PBM_SETPOS, static_cast<WPARAM>(done), 0);
            std::wstring name = p ? fs::path(p->path).filename().wstring() : L"";
            std::wstring row = (p && p->ok ? L"OK     " : L"ERROR  ") + name;
            if (p && !p->ok) {
                ++g_failedFiles;
                std::wostringstream hs; hs << L"   [0x" << std::hex << std::uppercase << static_cast<unsigned long>(p->hr) << L"]"; row += hs.str();
            }
            SendMessageW(g_log, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
            int cnt = static_cast<int>(SendMessageW(g_log, LB_GETCOUNT, 0, 0));
            if (cnt > 0) SendMessageW(g_log, LB_SETTOPINDEX, cnt - 1, 0);
            SetWindowTextW(g_progressText, (L"Procesados: " + std::to_wstring(done) + L" de " + std::to_wstring(g_totalFiles) + L"   |   " + name).c_str());
            SetTrayState(L"PSD Explorer - Procesando " + std::to_wstring(done) + L" de " + std::to_wstring(g_totalFiles));
            delete p; return 0;
        }
        case WM_APP_DONE: {
            bool cancelled = lp != 0;
            g_working = false;
            EnableWindow(g_generate, TRUE); EnableWindow(g_cancelBtn, FALSE);
            std::wstring s = cancelled ? L"Proceso cancelado." : (L"Terminado. Archivos procesados: " + std::to_wstring(static_cast<size_t>(wp)) + L".");
            SetWindowTextW(g_progressText, s.c_str());
            std::wstring tray = cancelled ? L"PSD Explorer - Proceso cancelado" :
                (L"PSD Explorer - Terminado: " + std::to_wstring(static_cast<size_t>(wp)) + L" archivos, " +
                 std::to_wstring(g_failedFiles) + L" errores");
            SetTrayState(tray, !cancelled);
            UpdateCacheInfo(); return 0;
        }
        case WM_CLOSE:
            if (g_working.load()) {
                if (MessageBoxW(hwnd, L"Todavía se están generando miniaturas. ¿Cancelo y cierro?", kAppName, MB_ICONQUESTION | MB_YESNO) != IDYES) return 0;
                g_cancel = true;
            }
            DestroyWindow(hwnd); return 0;
        case WM_DESTROY:
            RemoveTrayIcon();
            g_cancel = true;
            if (g_worker.joinable()) g_worker.join();
            DestroyTheme();
            PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int show) {
    HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX ic{sizeof(ic), ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&ic);
    InitTheme();

    WNDCLASSEXW pageWc{sizeof(pageWc)};
    pageWc.lpfnWndProc = PageProc; pageWc.hInstance = hInst; pageWc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    pageWc.hbrBackground = nullptr; pageWc.lpszClassName = L"PSDExplorerPage";
    RegisterClassExW(&pageWc);

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WndProc; wc.hInstance = hInst; wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = AppIcon(GetSystemMetrics(SM_CXICON)); wc.hIconSm = AppIcon(GetSystemMetrics(SM_CXSMICON));
    wc.hbrBackground = nullptr; wc.lpszClassName = L"PSDExplorerManager120";
    RegisterClassExW(&wc);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    RECT frame{0, 0, S(kSidebarW + kContentW), S(kWindowH)};
    AdjustWindowRect(&frame, style, FALSE);
    g_main = CreateWindowExW(0, wc.lpszClassName, kAppName, style, CW_USEDEFAULT, CW_USEDEFAULT,
                             frame.right - frame.left, frame.bottom - frame.top, nullptr, nullptr, hInst, nullptr);
    if (!g_main) { if (SUCCEEDED(co)) CoUninitialize(); return 1; }
    ShowWindow(g_main, show); UpdateWindow(g_main);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    if (SUCCEEDED(co)) CoUninitialize();
    return static_cast<int>(msg.wParam);
}
