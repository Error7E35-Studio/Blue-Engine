// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 包含于 UIGraphics 命名空间：只使用 Blue 原生面板和稳定的 IClientPanel。
// Included inside UIGraphics: use native Blue panels and the stable IClientPanel ABI only.
class RestartNotice final : public EngineRoot
{
    vgui::VPANEL previousModal = 0;

    bool OverButton() const
    {
        const auto cursor = UIInput::State();
        const auto state = UI().Read(id);
        int x = 0, y = 0;
        panelProvider.GetAbsPos(id, x, y);
        return cursor.x >= x + state.width / 2 - 46 &&
               cursor.x < x + state.width / 2 + 46 &&
               cursor.y >= y + state.height - 42 && cursor.y < y + state.height - 14;
    }

public:
    RestartNotice() : EngineRoot("BlueGraphicsRestartNotice") {}

    void Show()
    {
        if (!panelProvider.IsVisible(id))
            previousModal = UIInput::provider.GetAppModalSurface();
        panelProvider.SetVisible(id, true);
        surfaceProvider.MovePopupToFront(id);
        UIInput::provider.SetAppModalSurface(id);
    }

    void Close()
    {
        panelProvider.SetVisible(id, false);
        // 只恢复自己接管的模态状态，不覆盖后来打开的其他对话框。
        // Restore only our own modal ownership, never a newer dialog's state.
        if (UIInput::provider.GetAppModalSurface() == id)
            UIInput::provider.SetAppModalSurface(UI().Read(previousModal).id &&
                panelProvider.IsFullyVisible(previousModal) ? previousModal : 0);
        previousModal = 0;
        UIInput::provider.GetCalculatedFocus();
    }

    vgui::VPANEL GetCurrentKeyFocus() override
    {
        return panelProvider.IsFullyVisible(id) ? id : 0;
    }

    vgui::VPANEL IsWithinTraverse(int x, int y, bool) override
    {
        if (!panelProvider.IsFullyVisible(id)) return 0;
        int left = 0, top = 0;
        panelProvider.GetAbsPos(id, left, top);
        const auto state = UI().Read(id);
        return x >= left && y >= top && x < left + state.width && y < top + state.height ? id : 0;
    }

    bool RequestInfo(KeyValues* output) override
    {
        if (!output || strcmp(output->GetName(), "GetText")) return false;
        output->SetWString("text", L"需要重启 / Restart required");
        return true;
    }

    void PaintTraverse(bool, bool) override
    {
        if (!panelProvider.IsFullyVisible(id)) return;
        const auto state = UI().Read(id);
        auto* scheme = UIResources::schemes.GetIScheme(GetScheme());
        const auto font = scheme->GetFont("Default", false);
        surfaceProvider.PushMakeCurrent(id, false);
        surfaceProvider.DrawSetColor(scheme->GetColor("Frame.BgColor", Color(55, 60, 50, 255)));
        surfaceProvider.DrawFilledRect(0, 0, state.width, state.height);
        surfaceProvider.DrawSetColor(scheme->GetColor("Border.Bright", Color(135, 140, 125, 255)));
        surfaceProvider.DrawOutlinedRect(0, 0, state.width, state.height);

        const auto text = [&](const wchar_t* value, int x, int y) {
            surfaceProvider.DrawSetTextFont(font);
            surfaceProvider.DrawSetTextColor(scheme->GetColor("Label.TextColor", Color(225, 225, 210, 255)));
            surfaceProvider.DrawSetTextPos(x, y);
            surfaceProvider.DrawPrintText(value, int(wcslen(value)), vgui::FONT_DRAW_DEFAULT);
        };
        text(L"需要重启 / Restart required", 18, 16);
        text(L"图形 API 已保存，重启游戏后生效。", 18, 48);
        text(L"Graphics API saved. Restart the game to apply.", 18, 72);
        const int buttonLeft = state.width / 2 - 46;
        const int buttonTop = state.height - 42;
        surfaceProvider.DrawSetColor(OverButton() ? Color(110, 120, 90, 255) : Color(75, 85, 65, 255));
        surfaceProvider.DrawFilledRect(buttonLeft, buttonTop, buttonLeft + 92, buttonTop + 28);
        surfaceProvider.DrawSetColor(scheme->GetColor("Border.Bright", Color(135, 140, 125, 255)));
        surfaceProvider.DrawOutlinedRect(buttonLeft, buttonTop, buttonLeft + 92, buttonTop + 28);
        int width = 0, height = 0;
        surfaceProvider.GetTextSize(font, L"确定 / OK", width, height);
        text(L"确定 / OK", (state.width - width) / 2, buttonTop + (28 - height) / 2);
        surfaceProvider.PopMakeCurrent(id);
    }

    void OnMessage(const KeyValues* message, vgui::VPANEL) override
    {
        if (!message || !panelProvider.IsVisible(id)) return;
        const auto* event = message->GetName();
        const int code = const_cast<KeyValues*>(message)->GetInt("code");
        if (!strcmp(event, "MouseReleased") && code == MOUSE_LEFT && OverButton())
            Close();
        else if (!strcmp(event, "KeyCodeTyped") && (code == KEY_ENTER || code == KEY_ESCAPE))
            Close();
    }

    const char* GetClassName() override { return "BlueGraphicsRestartNotice"; }
};

std::unique_ptr<RestartNotice> restartNotice;
bool restartNoticePending = false;

void RequestRestartNotice() { restartNoticePending = true; }

void ClearRestartNotice()
{
    restartNoticePending = false;
    if (!restartNotice) return;
    restartNotice->Close();
    restartNotice->DeletePanel();
    restartNotice.reset();
}

void FrameRestartNotice()
{
    if (restartNoticePending)
    {
        if (!restartNotice)
        {
            restartNotice = std::make_unique<RestartNotice>();
            restartNotice->id = vguiProvider.AllocPanel();
            panelProvider.Init(restartNotice->id, restartNotice.get());
            panelProvider.SetParent(restartNotice->id, BlueBridge_GetEngineVGUIRoot(0));
            panelProvider.SetMouseInputEnabled(restartNotice->id, true);
            panelProvider.SetKeyBoardInputEnabled(restartNotice->id, true);
            surfaceProvider.CreatePopup(restartNotice->id, false, false, false, true, true);
            panelProvider.SetVisible(restartNotice->id, false);
        }
        restartNotice->Show();
        restartNoticePending = false;
    }
    if (!restartNotice || !panelProvider.IsVisible(restartNotice->id)) return;

    // 分辨率变化后重新居中，弹窗不依赖系统窗口，也不阻塞游戏线程。
    // Recenter after a resolution change; no OS window or blocking game-thread wait.
    int width = 0, height = 0;
    surfaceProvider.GetScreenSize(width, height);
    const int dialogWidth = (std::min)(480, width - 20);
    panelProvider.SetSize(restartNotice->id, dialogWidth, 170);
    panelProvider.SetPos(restartNotice->id, (width - dialogWidth) / 2, (height - 170) / 2);
}
