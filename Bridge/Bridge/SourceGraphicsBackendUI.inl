// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 原版 GameUI 保留隐藏的兼容控件；Blue 自有面板承接后端选择。
// Original GameUI keeps its compatibility control; Blue-owned panels handle backend selection.
// 仅使用稳定 IClientPanel 和原生面板/绘图 API，不调用原版私有控件的 C++ 虚表。
// Use stable IClientPanel plus native panel/drawing APIs, never private control vtables.
namespace UIGraphics {
class Choice final : public EngineRoot
{
public:
    bool menu = false, open = false;
    Choice* popup = nullptr;
    explicit Choice(bool isMenu) : EngineRoot(isMenu ? "BlueGraphicsBackendMenu" : "BlueGraphicsBackend"), menu(isMenu) {}
    bool Supports12()
    {
        BlueGraphicsDeviceInfo info{sizeof(info)};
        const auto& api = BlueWorldServiceBinding::Acquire<BlueGraphicsDeviceAPI>("BlueEngine_GetGraphicsDeviceAPI", 1);
        return api.Read(&info) == BlueEntityResult::Ok && (info.backend == 12 || !info.adapterFeatureLevel || info.adapterFeatureLevel >= 0xc100);
    }
    void Hide()
    {
        Choice* target = menu ? this : popup;
        if (!target) return;
        target->open = false;
        panelProvider.SetVisible(target->id, false);
        if (UIInput::provider.GetMouseCapture() == target->id) UIInput::provider.SetMouseCapture(0);
    }
    void Select(uint32_t backend)
    {
        if (BlueBridge_SelectGraphicsPreference(backend))
            for (const auto& item : UI().panels)
                if (auto* owner = item.second->client)
                    if (owner->GetName() && !strcmp(owner->GetName(), "OptionsDialog"))
                        vguiProvider.PostMessage(item.first, new KeyValues("ApplyButtonEnable"), id, 0);
        Hide();
    }
    vgui::VPANEL IsWithinTraverse(int x, int y, bool) override
    {
        if (!panelProvider.IsFullyVisible(id)) return 0;
        int ax, ay;panelProvider.GetAbsPos(id, ax, ay);
        const auto state = UI().Read(id);
        return x >= ax && y >= ay && x < ax + state.width && y < ay + state.height ? id : 0;
    }
    void PaintTraverse(bool, bool) override
    {
        if (!panelProvider.IsFullyVisible(id)) return;
        const auto state = UI().Read(id);
        auto* scheme = UIResources::schemes.GetIScheme(GetScheme());
        const auto font = scheme->GetFont("Default", false);
        surfaceProvider.PushMakeCurrent(id, false);
        surfaceProvider.DrawSetColor(scheme->GetColor("ListPanel.BgColor", Color(40, 43, 38, 255)));
        surfaceProvider.DrawFilledRect(0, 0, state.width, state.height);
        surfaceProvider.DrawSetColor(scheme->GetColor("Border.Bright", Color(130, 130, 120, 255)));
        surfaceProvider.DrawOutlinedRect(0, 0, state.width, state.height);
        const auto draw = [&](const wchar_t* text, int y, bool enabled) {
            surfaceProvider.DrawSetTextFont(font);
            surfaceProvider.DrawSetTextColor(enabled ? scheme->GetColor("Label.TextColor", Color(220, 220, 205, 255)) : Color(110, 110, 100, 255));
            surfaceProvider.DrawSetTextPos(6, y + (24 - surfaceProvider.GetFontTall(font)) / 2);
            surfaceProvider.DrawPrintText(text, int(wcslen(text)), vgui::FONT_DRAW_DEFAULT);
        };
        if (menu)
        {
            draw(L"DirectX v9.0", 0, false);
            draw(L"DirectX v11.0", 24, true);
            draw(L"DirectX v12.0", 48, Supports12());
            draw(L"OpenGL", 72, true);
            draw(L"Vulkan", 96, true);
            draw(L"Metal", 120, false);
        }
        else
        {
            const auto backend = BlueBridge_CurrentGraphicsPreference();
            draw(backend == 11 ? L"DirectX v11.0" : backend == 12 ? L"DirectX v12.0" : backend == 20 ? L"OpenGL" : L"Vulkan", 0, true);
            surfaceProvider.DrawSetTextPos(state.width - 14, (24 - surfaceProvider.GetFontTall(font)) / 2);
            surfaceProvider.DrawPrintText(L"v", 1, vgui::FONT_DRAW_DEFAULT);
        }
        surfaceProvider.PopMakeCurrent(id);
    }
    bool RequestInfo(KeyValues* output) override
    {
        if (strcmp(output->GetName(), "GetText")) return false;
        const auto backend = BlueBridge_CurrentGraphicsPreference();
        output->SetWString("text", backend == 11 ? L"DirectX v11.0" : backend == 12 ? L"DirectX v12.0" : backend == 20 ? L"OpenGL" : L"Vulkan");
        return true;
    }
    void OnMessage(const KeyValues* message, vgui::VPANEL) override
    {
        const char* event = message->GetName();
        if (!strcmp(event, "MouseCaptureLost")) { if (menu) Hide();return; }
        if (!strcmp(event, "MousePressed") && const_cast<KeyValues*>(message)->GetInt("code") == MOUSE_LEFT)
        {
            if (menu)
            {
                const auto cursor = UIInput::State();
                int x, y;panelProvider.GetAbsPos(id, x, y);
                const auto state = UI().Read(id);
                if (cursor.x < x || cursor.x >= x + state.width || cursor.y < y || cursor.y >= y + state.height) Hide();
                else if (cursor.y >= y + 24 && cursor.y < y + 48) Select(11);
                else if (cursor.y >= y + 48 && cursor.y < y + 72 && Supports12()) Select(12);
                else if (cursor.y >= y + 72 && cursor.y < y + 96) Select(20);
                else if (cursor.y >= y + 96 && cursor.y < y + 120) Select(30);
            }
            else if (popup)
            {
                if (popup->open) { Hide();return; }
                int x, y;panelProvider.GetAbsPos(id, x, y);
                int width, height;
                surfaceProvider.GetScreenSize(width, height);
                const auto popupSize = UI().Read(popup->id);
                int popupY = y + UI().Read(id).height;
                if (popupY + popupSize.height > height) popupY = (std::max)(0, y - popupSize.height);
                panelProvider.SetPos(popup->id, (std::clamp)(x, 0, (std::max)(0, width - popupSize.width)), popupY);
                panelProvider.SetVisible(popup->id, true);
                popup->open = true;
                surfaceProvider.MovePopupToFront(popup->id);
                UIInput::provider.SetMouseCapture(popup->id);
            }
        }
    }
    const char* GetClassName() override { return menu ? "BlueGraphicsBackendMenu" : "BlueGraphicsBackend"; }
};
#include "SourceGraphicsRestartNotice.inl"
struct Pair { std::unique_ptr<Choice> value, popup;vgui::VPANEL original = 0; };
std::map<vgui::VPANEL, Pair> controls;
void Destroy(Pair& item)
{
    item.value->Hide();item.popup->DeletePanel();item.value->DeletePanel();
}
void Clear()
{
    ClearRestartNotice();
    for (auto& item : controls) Destroy(item.second);
    controls.clear();
}
void Frame()
{
    FrameRestartNotice();
    for (auto it = controls.begin(); it != controls.end();)
        if (!UI().Read(it->first).id) { Destroy(it->second);it = controls.erase(it); } else ++it;
    std::vector<vgui::VPANEL> originals;
    for (const auto& entry : UI().panels)
        if (auto* client = entry.second->client)
            if (client->GetName() && !strcmp(client->GetName(), "dxlabel") &&
                !strcmp(client->GetClassName(), "ComboBox")) originals.push_back(entry.first);
    for (auto original : originals)
    {
        const auto source = UI().Read(original);
        auto found = controls.find(original);
        if (found == controls.end())
        {
            Pair item;
            item.original = original;
            item.value = std::make_unique<Choice>(false);
            item.popup = std::make_unique<Choice>(true);
            for (auto* panel : {item.value.get(), item.popup.get()})
            {
                panel->id = vguiProvider.AllocPanel();panelProvider.Init(panel->id, panel);
                panelProvider.SetMouseInputEnabled(panel->id, true);
            }
            item.value->popup = item.popup.get();
            panelProvider.SetParent(item.value->id, source.parent);
            panelProvider.SetParent(item.popup->id, item.value->id);
            surfaceProvider.CreatePopup(item.popup->id, false, false, false, true, false);
            panelProvider.SetVisible(item.popup->id, false);
            found = controls.emplace(original, std::move(item)).first;
        }
        auto& item = found->second;
        panelProvider.SetVisible(original, false);
        panelProvider.SetPos(item.value->id, source.x, source.y);
        panelProvider.SetSize(item.value->id, source.width, source.height);
        panelProvider.SetSize(item.popup->id, source.width, 144);
        const bool visible = panelProvider.IsFullyVisible(source.parent);
        panelProvider.SetVisible(item.value->id, visible);
        if (!visible) item.value->Hide();
    }
}
void BeforeMessage(vgui::IClientPanel* owner, KeyValues* message)
{
    if (!owner || !message || strcmp(message->GetName(), "Command")) return;
    const char* type = owner->GetClassName();
    if (!type || (strcmp(type, "COptionsDialog") && strcmp(type, "COptionsSubVideoAdvancedDlg"))) return;
    const char* command = message->GetString("command", "");
    // 外层“确定”可能先关闭窗口，再在下一帧执行 mat_savechanges。
    // Commit before outer OK closes the dialog and queued mat_savechanges runs next frame.
    if (!strcmp(type, "COptionsDialog") && (!_stricmp(command, "OK") || !_stricmp(command, "Apply")))
    {
        if (!BlueBridge_CommitGraphicsPreference())
            throw std::runtime_error("Could not save the selected graphics API.");
    }
    if (!_stricmp(command, "Cancel") || !_stricmp(command, "Close") || !_stricmp(command, "OnClose"))
    {
        BlueBridge_CancelGraphicsPreference();
        for (auto& item : controls) item.second.value->Hide();
    }
}
}
