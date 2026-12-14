// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueCrashScreenWin32.h"
#include "CrashLocalization.h"
#include "BlueCrashLog.h"
#include <algorithm>
#include <vector>
#include <atomic>
#include <cwchar>

#include <windows.h>
#include <tlhelp32.h>

#include <sstream>
#include <string>
#include <cstdint>

// Crash UI implementation / 崩溃界面实现
//
// 中文：文本首先按 UTF-8 解码，仅为兼容旧调用方才回退到系统 ANSI
// 代码页。新代码必须传 UTF-8，否则多语言文件名会丢失信息。
// English: Text is decoded as UTF-8 first and falls back to the system ANSI
// code page only for legacy callers. New callers must provide UTF-8 so
// multilingual file names remain lossless.

static BlueCrashInfo g_crashInfo{};



static std::wstring ToWide(const char* text)
{
    if (!text)
        return L"(null)";

    int len = MultiByteToWideChar(
        CP_UTF8,
        MB_ERR_INVALID_CHARS,
        text,
        -1,
        nullptr,
        0
    );

    UINT codePage = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;

    if (len <= 0)
    {
        codePage = CP_ACP;
        flags = 0;

        len = MultiByteToWideChar(
            CP_ACP,
            0,
            text,
            -1,
            nullptr,
            0
        );
    }

    if (len <= 0)
        return L"(invalid text)";

    std::wstring result;
    result.resize(static_cast<size_t>(len));

    MultiByteToWideChar(
        codePage,
        flags,
        text,
        -1,
        result.data(),
        len
    );

    if (!result.empty() && result.back() == L'\0')
        result.pop_back();

    return result;
}

// Cache diagnostics once. Repaints never reopen logs or enumerate modules.
static std::vector<std::wstring> g_modules, g_logLines;
static int g_logOffset=0, g_logPage=8;
static void PrepareDiagnostics(const BlueCrashInfo& info)
{
    g_modules.clear();g_logLines.clear();g_logOffset=0;
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPMODULE,GetCurrentProcessId());
    if(snapshot!=INVALID_HANDLE_VALUE){
        MODULEENTRY32W module{};module.dwSize=sizeof(module);
        if(Module32FirstW(snapshot,&module))do{
            const uintptr_t base=reinterpret_cast<uintptr_t>(module.modBaseAddr),end=base+module.modBaseSize;
            const uintptr_t fault=reinterpret_cast<uintptr_t>(info.exceptionAddress);
            const bool hit=fault>=base && fault<end;
            const bool own=module.hModule==GetModuleHandleW(nullptr) ||
                !_wcsicmp(module.szModule,L"tier0.dll") || !_wcsicmp(module.szModule,L"Engine.dll") ||
                !_wcsicmp(module.szModule,L"Bridge.dll") || !_wcsicmp(module.szModule,L"client.dll") ||
                !_wcsicmp(module.szModule,L"server.dll") || !_wcsicmp(module.szModule,L"VPhysics-Jolt.dll") ||
                !_wcsicmp(module.szModule,L"IArchitecture.dll") || !_wcsicmp(module.szModule,L"OpenAL32.dll") ||
                !_wcsicmp(module.szModule,L"MaterialSystem_bgfx.dll") || !_wcsicmp(module.szModule,L"shaderdx11.dll") ||
                !_wcsicmp(module.szModule,L"shaderdx12.dll") || !_wcsicmp(module.szModule,L"shadervk.dll") ||
                !_wcsicmp(module.szModule,L"shaderogl.dll") || !_wcsicmp(module.szModule,L"shadermtl.dll");
            if(own||hit){wchar_t row[400]{};swprintf_s(row,L"%016llX  %016llX  %s%s",
                static_cast<unsigned long long>(base),static_cast<unsigned long long>(end),module.szModule,hit?L"  <FAULT>":L"");
                if(hit)g_modules.insert(g_modules.begin(),row);else g_modules.emplace_back(row);}
        }while(Module32NextW(snapshot,&module));
        CloseHandle(snapshot);
    }
    if(g_modules.empty())g_modules.emplace_back(BlueCrashLocalization::GetText().unavailableModules);
    std::wstring logs=ToWide(BlueCrashLog::Frozen());
    if(logs.find(L"(No recent log records.)")==0)logs=BlueCrashLocalization::GetText().noLogs;
    else if(logs.find(L"(Recent log snapshot unavailable:")==0)logs=BlueCrashLocalization::GetText().unavailableLog;
    size_t start=0;
    while(start<logs.size()){
        size_t end=logs.find(L'\n',start);if(end==std::wstring::npos)end=logs.size();
        auto row=logs.substr(start,end-start);if(!row.empty()&&row.back()==L'\r')row.pop_back();
        g_logLines.push_back(row);start=end+1;
    }
}
static void DrawBlueCrashScreen(HWND hwnd,HDC dc,const BlueCrashInfo& info)
{
    RECT rect{};GetClientRect(hwnd,&rect);
    HBRUSH brush=CreateSolidBrush(RGB(0,0,170));FillRect(dc,&rect,brush);DeleteObject(brush);
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(224,224,224));
    const int margin=(std::max)(12,(std::min)(24,int(rect.right)/40));
    const int line=rect.bottom<620?16:18;
    HFONT mono=CreateFontW(-(line-2),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,NONANTIALIASED_QUALITY,FIXED_PITCH|FF_MODERN,L"Consolas");
    HFONT face=CreateFontW(-48,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,FIXED_PITCH|FF_MODERN,L"Consolas");
    HFONT title=CreateFontW(-22,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    HGDIOBJ old=SelectObject(dc,face);TextOutW(dc,margin,margin,L":(",2);
    SelectObject(dc,title);
    const auto& t=BlueCrashLocalization::GetText();
    RECT heading{margin+64,margin+15,rect.right-margin,margin+52};
    DrawTextW(dc,t.title.c_str(),-1,&heading,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
    SelectObject(dc,mono);
    int y=margin+64;
    auto row=[&](const std::wstring& text){RECT box{margin,y,rect.right-margin,y+line};
        DrawTextW(dc,text.c_str(),-1,&box,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);y+=line;};
    auto rule=[&](){MoveToEx(dc,margin,y+line/2,nullptr);HPEN pen=CreatePen(PS_SOLID,1,RGB(192,192,192));
        HGDIOBJ previous=SelectObject(dc,pen);LineTo(dc,rect.right-margin,y+line/2);SelectObject(dc,previous);DeleteObject(pen);y+=line;};
    wchar_t data[512]{};swprintf_s(data,L"*** STOP: 0x%08X  (0x%016llX)",info.exceptionCode,
        static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(info.exceptionAddress)));row(data);
    row(t.reason+L": "+BlueCrashLocalization::GetReasonText(info.reason,info.exceptionCode));
    row(t.originalReason+L": "+ToWide(info.reason));
    row(t.file+L": "+ToWide(info.file)+L" : "+std::to_wstring(info.line));
    row(t.function+L": "+ToWide(info.function));
    swprintf_s(data,L"PID: %lu    TID: %lu    POINTER: %u-bit",GetCurrentProcessId(),GetCurrentThreadId(),unsigned(sizeof(void*)*8));row(data);
    rule();
    row(t.moduleHeader);
    const int moduleRows=(std::min)(int(g_modules.size()),(std::max)(2,(std::min)(8,(int(rect.bottom)-280)/(line*4))));
    for(int i=0;i<moduleRows;++i)row(g_modules[i]);
    rule();
    g_logPage=(std::max)(1,(int(rect.bottom)-margin-line*3-y)/line-1);
    g_logOffset=(std::max)(0,(std::min)(g_logOffset,int(g_logLines.size())-g_logPage));
    const int first=(std::max)(0,int(g_logLines.size())-g_logPage-g_logOffset);
    const int last=(std::min)(int(g_logLines.size()),first+g_logPage);
    swprintf_s(data,L"%s  [%d-%d / %zu]   %s",t.recentLog.c_str(),first+1,last,g_logLines.size(),t.navigation.c_str());row(data);
    for(int i=first;i<last;++i)row(g_logLines[i]);
    y=rect.bottom-margin-line*2;
    row(L"crash_logs/blue_engine_crash.log | crash_logs/blue_engine_crash.dmp");
    row(t.pressExit);
    SelectObject(dc,old);DeleteObject(mono);DeleteObject(face);DeleteObject(title);
}

// Key messages can still target a previously focused GameUI child. Handle
// dismissal before HWND filtering; also poll fresh presses if legacy messages
// are unavailable. Never dismiss for keys typed in a different application.
static std::atomic<unsigned> g_dismissArmed{0};
static constexpr UINT CrashFocusMessage=WM_APP+0x241;
static bool ForegroundIsOurs(){
    DWORD process=0;GetWindowThreadProcessId(GetForegroundWindow(),&process);
    return process==GetCurrentProcessId();
}
static unsigned DismissBit(WPARAM key){return key==VK_RETURN?1u:key==VK_ESCAPE?2u:0u;}
static void DismissMessage(const MSG& msg){
    const unsigned bit=DismissBit(msg.wParam);if(!bit)return;
    if(msg.message==WM_KEYUP || msg.message==WM_SYSKEYUP){g_dismissArmed.fetch_or(bit);return;}
    if((msg.message==WM_KEYDOWN || msg.message==WM_SYSKEYDOWN) &&
       !(msg.lParam&(LPARAM(1)<<30)) && (g_dismissArmed.load()&bit) && ForegroundIsOurs())
        TerminateProcess(GetCurrentProcess(),1);
}
static void PollDismissKeys(){
    const bool foreground=ForegroundIsOurs();
    for(int key:{VK_RETURN,VK_ESCAPE}){
        const unsigned bit=DismissBit(key);const bool down=(GetAsyncKeyState(key)&0x8000)!=0;
        if(!down)g_dismissArmed.fetch_or(bit);
        else if(!foreground)g_dismissArmed.fetch_and(~bit);
        else if(g_dismissArmed.load()&bit)TerminateProcess(GetCurrentProcess(),1);
    }
}

static LRESULT CALLBACK CrashChildProc(
    HWND hwnd,
    UINT msg,
    WPARAM wParam,
    LPARAM lParam
)
{
    switch (msg)
    {
    case CrashFocusMessage:
        if(ForegroundIsOurs())SetFocus(hwnd);return 0;
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO*>(lParam)->ptMinTrackSize={640,480};return 0;
    case WM_PAINT:
    {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);

        DrawBlueCrashScreen(hwnd, dc, g_crashInfo);

        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_SIZE:
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;

    case WM_MOUSEWHEEL:
        g_logOffset += GET_WHEEL_DELTA_WPARAM(wParam)>0 ? 3 : -3;
        InvalidateRect(hwnd,nullptr,FALSE);return 0;
    case WM_GETDLGCODE:return DLGC_WANTALLKEYS;
    case WM_LBUTTONDOWN:SetFocus(hwnd);return 0;
    case WM_KEYDOWN:
        if(wParam==VK_PRIOR || wParam==VK_UP || wParam==VK_HOME){
            g_logOffset += wParam==VK_HOME ? int(g_logLines.size()) : wParam==VK_UP ? 1 : g_logPage;
            InvalidateRect(hwnd,nullptr,FALSE);return 0;
        }
        if(wParam==VK_NEXT || wParam==VK_DOWN || wParam==VK_END){
            g_logOffset = wParam==VK_END ? 0 : g_logOffset-(wParam==VK_DOWN ? 1 : g_logPage);
            InvalidateRect(hwnd,nullptr,FALSE);return 0;
        }
        if (wParam == VK_RETURN || wParam == VK_ESCAPE)
        {
            MSG key{};key.hwnd=hwnd;key.message=msg;key.wParam=wParam;key.lParam=lParam;
            DismissMessage(key);
        }
        return 0;

    case WM_CLOSE:
    case WM_DESTROY:
    case WM_NCDESTROY:
        TerminateProcess(GetCurrentProcess(), 1);
        return 0;

    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

static constexpr const wchar_t* CrashUIProperty=L"BlueEngine.CrashUI";
static constexpr const wchar_t* CrashHostReady=L"BlueEngine.CrashHostReady";
static std::atomic<HWND> g_childCrashWindow{nullptr};
// A worker-owned child remains inside the original host client area. The host
// procedure never calls the abandoned game procedure, including sent messages.
static LRESULT CALLBACK CrashHostProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp)
{
    switch(msg){
    case WM_CLOSE:case WM_DESTROY:case WM_NCDESTROY:
        TerminateProcess(GetCurrentProcess(),1);return 0;
    case WM_SETFOCUS:
        if(HWND child=g_childCrashWindow.load(std::memory_order_acquire))PostMessageW(child,CrashFocusMessage,0,0);
        return 0;
    case WM_ACTIVATE:
        if(LOWORD(wp)!=WA_INACTIVE)if(HWND child=g_childCrashWindow.load(std::memory_order_acquire))PostMessageW(child,CrashFocusMessage,0,0);
        return DefWindowProcW(hwnd,msg,wp,lp);
    case WM_SIZE:{
        RECT r{};GetClientRect(hwnd,&r);
        if(HWND child=g_childCrashWindow.load(std::memory_order_acquire))SetWindowPos(child,HWND_TOP,0,0,r.right,r.bottom,
            SWP_NOACTIVATE|SWP_ASYNCWINDOWPOS);return 0;
    }
    case WM_KEYDOWN:case WM_KEYUP:case WM_SYSKEYDOWN:case WM_SYSKEYUP:case WM_MOUSEWHEEL:
        if(HWND child=g_childCrashWindow.load(std::memory_order_acquire))PostMessageW(child,msg,wp,lp);return 0;
    default:return DefWindowProcW(hwnd,msg,wp,lp);
    }
}
static void ReplaceProcedure(HWND window,WNDPROC procedure)
{
    SetLastError(ERROR_SUCCESS);
    const auto previous=SetWindowLongPtrW(window,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(procedure));
    if(!previous && GetLastError()!=ERROR_SUCCESS)TerminateProcess(GetCurrentProcess(),1);
}
void BlueCrashScreenWin32::PumpHostMessages(void* host)
{
    HWND window=static_cast<HWND>(host);
    // Before takeover, pumping could execute the original game's sent messages.
    if(!window || !GetPropW(window,CrashHostReady))return;
    MSG msg{};
    for(unsigned budget=0;budget<64 && PeekMessageW(&msg,nullptr,0,0,PM_REMOVE);++budget){
        DismissMessage(msg);
        if(msg.message==WM_QUIT)TerminateProcess(GetCurrentProcess(),1);
        if(msg.hwnd!=window || msg.message==WM_TIMER || msg.message==0x0118){
            if(msg.hwnd && msg.message==WM_PAINT)ValidateRect(msg.hwnd,nullptr);
            continue;
        }
        TranslateMessage(&msg);DispatchMessageW(&msg);
    }
}
[[noreturn]]
void BlueCrashScreenWin32::ShowCrashWindowAndExit(const BlueCrashInfo& info,void* targetHwnd)
{
    const HWND parent=static_cast<HWND>(targetHwnd);
    const bool hasHost=parent && IsWindow(parent);
    g_dismissArmed.store(((GetAsyncKeyState(VK_RETURN)&0x8000)?0u:1u)|((GetAsyncKeyState(VK_ESCAPE)&0x8000)?0u:2u));
    g_crashInfo=info;PrepareDiagnostics(info);
    HWND window=nullptr;
    {
        // A fresh GDI child gets its own DWM surface. GDI on a former flip-model
        // swap-chain HWND can remain invisible even when GetDC/PrintWindow succeed.
        HINSTANCE instance=GetModuleHandleW(nullptr);
        const wchar_t* name=hasHost?L"BlueEngineCrashChildWindow":L"BlueEngineCrashWindow";
        WNDCLASSW wc{};wc.lpfnWndProc=CrashChildProc;wc.hInstance=instance;wc.lpszClassName=name;
        wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
        if(!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)TerminateProcess(GetCurrentProcess(),1);
        RECT rect{100,100,1124,868};
        if(hasHost){
            ReplaceProcedure(parent,CrashHostProc);
            // CreateWindow sends parent notifications synchronously. Let its owner
            // pump the already-replaced procedure BEFORE creating a worker child.
            if(!SetPropW(parent,CrashHostReady,reinterpret_cast<HANDLE>(1)))TerminateProcess(GetCurrentProcess(),1);
            GetClientRect(parent,&rect);
        }
        window=CreateWindowExW(hasHost?0:WS_EX_APPWINDOW,name,BlueCrashLocalization::GetText().title.c_str(),
            hasHost?WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS:WS_OVERLAPPEDWINDOW|WS_VISIBLE,
            rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top,hasHost?parent:nullptr,nullptr,instance,nullptr);
        if(!window)TerminateProcess(GetCurrentProcess(),1);
        if(hasHost)g_childCrashWindow.store(window,std::memory_order_release);
    }
    // Publish only after both the host and crash procedures are safe to dispatch.
    if(!SetPropW(hasHost?parent:window,CrashUIProperty,window))TerminateProcess(GetCurrentProcess(),1);
    ClipCursor(nullptr);ReleaseCapture();
    if(hasHost)ShowWindowAsync(parent,SW_RESTORE);
    SetForegroundWindow(hasHost?parent:window);SetFocus(window);
    RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_UPDATENOW);
    MSG msg{};
    for(;;){
        PollDismissKeys();
        for(unsigned budget=0;budget<64 && PeekMessageW(&msg,nullptr,0,0,PM_REMOVE);++budget){
            DismissMessage(msg);
            if(msg.message==WM_QUIT)TerminateProcess(GetCurrentProcess(),1);
            PollDismissKeys();
            if((msg.hwnd!=window && (!hasHost || msg.hwnd!=parent)) || msg.message==WM_TIMER || msg.message==0x0118){
                if(msg.hwnd && msg.message==WM_PAINT)ValidateRect(msg.hwnd,nullptr);
                continue;
            }
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        PollDismissKeys();
        Sleep(15);
    }
}
