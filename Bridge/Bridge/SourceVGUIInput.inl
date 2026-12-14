// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK 按键/消息名称仅在此转换，原生状态机负责按键、上下文与面板约束。
// Translate SDK key/message names here; the native state machine owns buttons, contexts and panel
// constraints.
namespace UIInput
{
BlueUIInputState State()
{
    BlueUIInputState s{};
    Need(UI().input->Read(UI().inputState, &s), "Read native UI input");
    return s;
}
void Set(BlueUIInputField field, vgui::VPANEL value)
{
    if (value > UINT32_MAX)
        throw std::runtime_error("Invalid SDK panel handle.");
    Need(UI().input->Set(UI().inputState, field, uint32_t(value)), "Set native UI input");
}
unsigned Native(ButtonCode_t code)
{
    if (code >= MOUSE_LEFT && code <= MOUSE_5)
        return unsigned(code - MOUSE_LEFT);
    return BlueSourceInput::Native(code);
}
ButtonCode_t Source(int code)
{
    return code >= 0 && code < 5 ? ButtonCode_t(MOUSE_LEFT + code) : BlueSourceInput::Source(unsigned(code));
}
void Post(vgui::VPANEL panel, const char *name, const char *field = nullptr, int value = 0)
{
    if (!panel || !UI().Read(panel).id)
        return;
    auto *kv = new KeyValues(name);
    if (field)
        kv->SetInt(field, value);
    vguiProvider.PostMessage(panel, kv, 0, 0);
}
void __cdecl Event(void *, uint32_t, BlueUIInputEvent, int32_t, int32_t);
class Input final : public vgui::IInputInternal
{
    friend void __cdecl Event(void *, uint32_t, BlueUIInputEvent, int32_t, int32_t);
    vgui::HCursor cursor = 0;
    vgui::VPANEL lastMouse = 0, lastFocus = 0;
    std::vector<vgui::VPANEL> listeners;
    void *imeWindow = nullptr;
    bool Feed(BlueUIInputEvent kind, int a, int b = 0, bool notify = true)
    {
        uint32_t target = 0;
        Need(UI().input->Feed(UI().inputState, kind, a, b, notify ? 1u : 0u, &target),
             "Feed native UI event");
        return target != 0;
    }
    bool Button(ButtonCode_t code, BlueUIInputQuery query)
    {
        const auto n = Native(code);
        if (n >= BLUE_PLATFORM_BUTTONS)
            return false;
        uint32_t value = 0;
        Need(UI().input->Button(UI().inputState, n, query, &value), "Query native UI button");
        return value != 0;
    }
    void MouseTransitions()
    {
        const auto current = State().mouseOver;
        if (current == lastMouse)
            return;
        const auto old = lastMouse;
        lastMouse = current;
        Post(old, "CursorExited");
        Post(current, "CursorEntered");
    }
    void Focus(vgui::VPANEL panel)
    {
        Set(BlueUIInputField::Focus, panel);
        const auto current = State().focus;
        if (current == lastFocus)
            return;
        const auto previous = lastFocus;
        lastFocus = current;
        if (previous && UI().Read(previous).id)
        {
            panelProvider.InternalFocusChanged(previous, true);
            Post(previous, "KillFocus");
        }
        if (current && UI().Read(current).id)
        {
            panelProvider.InternalFocusChanged(current, false);
            Post(current, "SetFocus");
        }
    }

  public:
    void Reset()
    {
        listeners.clear();
        lastMouse = lastFocus = 0;
        cursor = 0;
        imeWindow = nullptr;
    }
    void SetMouseFocus(vgui::VPANEL panel) override
    {
        Set(BlueUIInputField::MouseOver, panel);
        MouseTransitions();
    }
    void SetMouseCapture(vgui::VPANEL panel) override
    {
        const auto previous = State().capture;
        Set(BlueUIInputField::Capture, panel);
        const auto &platform =
            BlueWorldServiceBinding::Acquire<BluePlatformInputAPI>("BlueEngine_GetPlatformInputAPI", 1);
        Need(UI().platform->Capture(panel ? platform.HostWindow() : nullptr), "Set native mouse capture");
        if (previous && previous != panel)
            Post(previous, "MouseCaptureLost");
    }
    void GetKeyCodeText(vgui::KeyCode code, char *out, int capacity) override
    {
        if (out && capacity > 0)
            strncpy_s(out, capacity, BlueSourceInput::Name(code), _TRUNCATE);
    }
    vgui::VPANEL GetFocus() override
    {
        return State().focus;
    }
    vgui::VPANEL GetCalculatedFocus() override
    {
        auto state = State();
        if (!state.root)
        {
            Set(BlueUIInputField::Root, BlueBridge_GetEngineVGUIRoot(0));
            state = State();
        }
        // 已隐藏的模态窗口不能继续拦截输入或让整个设置窗口失去焦点。
        // A hidden modal must not keep blocking input or unfocus the visible settings dialog.
        if (state.modal && (!panelProvider.IsFullyVisible(state.modal) || !panelProvider.IsEnabled(state.modal) ||
                            surfaceProvider.IsMinimized(state.modal)))
        {
            Set(BlueUIInputField::Modal, 0);
            state = State();
        }
        if (state.capture && !panelProvider.IsFullyVisible(state.capture))
        {
            SetMouseCapture(0);
            state = State();
        }
        vgui::VPANEL focused = 0;
        const auto acceptsFocus = [&](vgui::VPANEL panel) {
            if (!panel || !panelProvider.IsFullyVisible(panel)) return false;
            for (auto p = panel; p; p = panelProvider.GetParent(p))
                if (!panelProvider.IsEnabled(p) || surfaceProvider.IsMinimized(p)) return false;
            const auto within = [&](vgui::VPANEL ancestor) {
                return !ancestor || panel == ancestor || panelProvider.HasParent(panel, ancestor);
            };
            if (!within(state.root) || !within(state.modal)) return false;
            return !state.subtree || within(state.subtree) == bool(state.restrictSubtree);
        };
        // SDK 控件维护自己的标签导航状态；只把它给出的原生面板 ID 写回原生焦点约束。
        // SDK controls own tab navigation; only their returned native panel ID is passed to native focus
        // validation.
        for (int n = surfaceProvider.GetPopupCount() - 1; n >= 0 && !focused; --n)
        {
            const auto popup = surfaceProvider.GetPopup(n);
            if (UI().Read(popup).id && panelProvider.IsFullyVisible(popup) &&
                panelProvider.IsEnabled(popup) && !surfaceProvider.IsMinimized(popup) &&
                panelProvider.IsKeyBoardInputEnabled(popup))
            {
                const auto candidate = panelProvider.GetCurrentKeyFocus(popup);
                if (acceptsFocus(candidate)) focused = candidate;
                // 重建分辨率布局时叶控件可能暂时不存在；焦点仍属于可见的顶层窗口。
                // During resolution relayout, keep focus on the visible popup until a leaf is available.
                else if (acceptsFocus(popup)) focused = popup;
            }
        }
        if (!focused && state.root)
        {
            const auto children = UI().Read(state.root);
            auto &list = panelProvider.GetChildren(state.root);
            std::vector<vgui::VPANEL> copy;
            for (int n = 0; n < list.Count(); ++n)
                copy.push_back(list[n]);
            for (auto it = copy.rbegin(); it != copy.rend() && !focused; ++it)
                if (UI().Read(*it).id && panelProvider.IsFullyVisible(*it))
                {
                    const auto candidate = panelProvider.GetCurrentKeyFocus(*it);
                    if (acceptsFocus(candidate)) focused = candidate;
                }
        }
        Focus(focused);
        return State().focus;
    }
    vgui::VPANEL GetMouseOver() override
    {
        return State().mouseOver;
    }
    void SetCursorPos(int x, int y) override
    {
        const auto &api =
            BlueWorldServiceBinding::Acquire<BluePlatformInputAPI>("BlueEngine_GetPlatformInputAPI", 1);
        Need(UI().platform->Cursor(api.HostWindow(), &x, &y, 1), "Set native cursor position");
        Feed(BlueUIInputEvent::Cursor, x, y);
        MouseTransitions();
    }
    void GetCursorPos(int &x, int &y) override
    {
        const auto s = State();
        x = s.x;
        y = s.y;
    }
    bool WasMousePressed(vgui::MouseCode code) override
    {
        return Button(code, BlueUIInputQuery::Pressed);
    }
    bool WasMouseDoublePressed(vgui::MouseCode code) override
    {
        return Button(code, BlueUIInputQuery::Doubled);
    }
    bool IsMouseDown(vgui::MouseCode code) override
    {
        return Button(code, BlueUIInputQuery::Down);
    }
    void SetCursorOveride(vgui::HCursor value) override
    {
        cursor = value;
    }
    vgui::HCursor GetCursorOveride() override
    {
        return cursor;
    }
    bool WasMouseReleased(vgui::MouseCode code) override
    {
        return Button(code, BlueUIInputQuery::Released);
    }
    bool WasKeyPressed(vgui::KeyCode code) override
    {
        return Button(code, BlueUIInputQuery::Pressed);
    }
    bool IsKeyDown(vgui::KeyCode code) override
    {
        return Button(code, BlueUIInputQuery::Down);
    }
    bool WasKeyTyped(vgui::KeyCode code) override
    {
        return Button(code, BlueUIInputQuery::Typed);
    }
    bool WasKeyReleased(vgui::KeyCode code) override
    {
        return Button(code, BlueUIInputQuery::Released);
    }
    vgui::VPANEL GetAppModalSurface() override
    {
        return State().modal;
    }
    void SetAppModalSurface(vgui::VPANEL panel) override
    {
        Set(BlueUIInputField::Modal, panel);
        GetCalculatedFocus();
    }
    void ReleaseAppModalSurface() override
    {
        Set(BlueUIInputField::Modal, 0);
        GetCalculatedFocus();
    }
    void GetCursorPosition(int &x, int &y) override
    {
        // 返回当前输入事件的坐标快照，不能用晚到的系统坐标破坏拖动消息顺序。
        // Return the input snapshot; a later OS cursor sample must not reorder drag events.
        const auto state = State();
        x = state.x;
        y = state.y;
    }
    void SetIMEWindow(void *window) override
    {
        imeWindow = window;
    }
    void *GetIMEWindow() override
    {
        return imeWindow;
    }
    // 未建立 IMM/TSF 会话时不制造候选词或语言句柄。
    // No candidate data or language handles are fabricated without an IMM/TSF session.
    void OnChangeIME(bool) override
    {
        Unsupported("IME language switching is not connected to native TSF/IMM.");
    }
    int GetCurrentIMEHandle() override
    {
        return 0;
    }
    int GetEnglishIMEHandle() override
    {
        return 0;
    }
    void GetIMELanguageName(wchar_t *out, int bytes) override
    {
        if (out && bytes >= 2)
            *out = 0;
    }
    void GetIMELanguageShortCode(wchar_t *out, int bytes) override
    {
        if (out && bytes >= 2)
            *out = 0;
    }
    int GetIMELanguageList(LanguageItem *, int) override
    {
        return 0;
    }
    int GetIMEConversionModes(ConversionModeItem *, int) override
    {
        return 0;
    }
    int GetIMESentenceModes(SentenceModeItem *, int) override
    {
        return 0;
    }
    void OnChangeIMEByHandle(int) override
    {
        Unsupported("Native IME session is unavailable.");
    }
    void OnChangeIMEConversionModeByHandle(int) override
    {
        Unsupported("Native IME conversion is unavailable.");
    }
    void OnChangeIMESentenceModeByHandle(int) override
    {
        Unsupported("Native IME sentence mode is unavailable.");
    }
    void OnInputLanguageChanged() override
    {
        Unsupported("Native IME language notification is unavailable.");
    }
    void OnIMEStartComposition() override
    {
        Unsupported("Native IME composition is unavailable.");
    }
    void OnIMEComposition(int) override
    {
        Unsupported("Native IME composition is unavailable.");
    }
    void OnIMEEndComposition() override
    {
        Unsupported("Native IME composition is unavailable.");
    }
    void OnIMEShowCandidates() override
    {
        Unsupported("Native IME candidates are unavailable.");
    }
    void OnIMEChangeCandidates() override
    {
        Unsupported("Native IME candidates are unavailable.");
    }
    void OnIMECloseCandidates() override
    {
        Unsupported("Native IME candidates are unavailable.");
    }
    void OnIMERecomputeModes() override
    {
        Unsupported("Native IME modes are unavailable.");
    }
    int GetCandidateListCount() override
    {
        return 0;
    }
    void GetCandidate(int, wchar_t *out, int bytes) override
    {
        if (out && bytes >= 2)
            *out = 0;
    }
    int GetCandidateListSelectedItem() override
    {
        return -1;
    }
    int GetCandidateListPageSize() override
    {
        return 0;
    }
    int GetCandidateListPageStart() override
    {
        return 0;
    }
    void SetCandidateWindowPos(int, int) override
    {
        Unsupported("Native IME candidate window is unavailable.");
    }
    bool GetShouldInvertCompositionString() override
    {
        return false;
    }
    bool CandidateListStartsAtOne() override
    {
        return false;
    }
    void SetCandidateListPageStart(int) override
    {
        Unsupported("Native IME candidate paging is unavailable.");
    }
    void SetMouseCaptureEx(vgui::VPANEL panel, vgui::MouseCode) override
    {
        SetMouseCapture(panel);
    }
    void RegisterKeyCodeUnhandledListener(vgui::VPANEL panel) override
    {
        if (UI().Read(panel).id && std::find(listeners.begin(), listeners.end(), panel) == listeners.end())
            listeners.push_back(panel);
    }
    void UnregisterKeyCodeUnhandledListener(vgui::VPANEL panel) override
    {
        std::erase(listeners, panel);
    }
    void OnKeyCodeUnhandled(int code) override
    {
        const auto copy = listeners;
        for (auto panel : copy)
            Post(panel, "KeyCodeUnhandled", "code", code);
    }
    void SetModalSubTree(vgui::VPANEL root, vgui::VPANEL listener, bool restrictMessages) override
    {
        Set(BlueUIInputField::Subtree, root);
        Set(BlueUIInputField::Listener, listener);
        Set(BlueUIInputField::RestrictSubtree, restrictMessages ? 1 : 0);
        Post(root, "ModalSubTree", "state", restrictMessages ? 1 : 0);
    }
    void ReleaseModalSubTree() override
    {
        Set(BlueUIInputField::Subtree, 0);
        Set(BlueUIInputField::Listener, 0);
    }
    vgui::VPANEL GetModalSubTree() override
    {
        return State().subtree;
    }
    void SetModalSubTreeReceiveMessages(bool state) override
    {
        Set(BlueUIInputField::RestrictSubtree, state ? 1 : 0);
        Post(State().subtree, "ModalSubTree", "state", state ? 1 : 0);
    }
    bool ShouldModalSubTreeReceiveMessages() const override
    {
        return State().restrictSubtree != 0;
    }
    vgui::VPANEL GetMouseCapture() override
    {
        return State().capture;
    }
    void RunFrame() override
    {
        GetCalculatedFocus();
        Need(UI().input->Poll(UI().inputState), "Poll native UI input");
        MouseTransitions();
    }
    void UpdateMouseFocus(int x, int y) override
    {
        Feed(BlueUIInputEvent::Cursor, x, y, false);
        MouseTransitions();
    }
    void PanelDeleted(vgui::VPANEL panel) override
    {
        Need(UI().input->Deleted(UI().inputState, uint32_t(panel)), "Forget deleted input panel");
        std::erase(listeners, panel);
        if (lastMouse == panel)
            lastMouse = 0;
        if (lastFocus == panel)
            lastFocus = 0;
    }
    bool InternalCursorMoved(int x, int y) override
    {
        const bool target = Feed(BlueUIInputEvent::Cursor, x, y);
        MouseTransitions();
        return target;
    }
    bool InternalMousePressed(vgui::MouseCode code) override
    {
        return Feed(BlueUIInputEvent::Press, int(Native(code)));
    }
    bool InternalMouseDoublePressed(vgui::MouseCode code) override
    {
        return Feed(BlueUIInputEvent::DoublePress, int(Native(code)));
    }
    bool InternalMouseReleased(vgui::MouseCode code) override
    {
        return Feed(BlueUIInputEvent::Release, int(Native(code)));
    }
    bool InternalMouseWheeled(int delta) override
    {
        return Feed(BlueUIInputEvent::Wheel, delta);
    }
    bool InternalKeyCodePressed(vgui::KeyCode code) override
    {
        return Feed(BlueUIInputEvent::Press, int(Native(code)));
    }
    void InternalKeyCodeTyped(vgui::KeyCode code) override
    {
        Feed(BlueUIInputEvent::Typed, int(Native(code)));
    }
    void InternalKeyTyped(wchar_t value) override
    {
        Post(GetFocus(), "KeyTyped", "unichar", int(value));
    }
    bool InternalKeyCodeReleased(vgui::KeyCode code) override
    {
        return Feed(BlueUIInputEvent::Release, int(Native(code)));
    }
    vgui::HInputContext CreateInputContext() override
    {
        uint32_t id = 0;
        Need(UI().input->Context(UI().inputState, 0, &id, 0), "Create native input context");
        return int(id);
    }
    void DestroyInputContext(vgui::HInputContext id) override
    {
        auto value = uint32_t(id);
        Need(UI().input->Context(UI().inputState, 1, &value, 0), "Destroy native input context");
    }
    void AssociatePanelWithInputContext(vgui::HInputContext id, vgui::VPANEL panel) override
    {
        auto value = uint32_t(id);
        Need(UI().input->Context(UI().inputState, 2, &value, uint32_t(panel)), "Bind native input root");
    }
    void ActivateInputContext(vgui::HInputContext id) override
    {
        auto value = uint32_t(id);
        Need(UI().input->Context(UI().inputState, 3, &value, 0), "Activate native input context");
    }
    void PostCursorMessage() override
    {
        const auto s = State();
        Feed(BlueUIInputEvent::Cursor, s.x, s.y);
    }
    void UpdateCursorPosInternal(int x, int y) override
    {
        Feed(BlueUIInputEvent::Cursor, x, y, false);
    }
    void HandleExplicitSetCursor() override {} // Cursor writes are synchronous in the native platform API.
    void SetKeyCodeState(vgui::KeyCode code, bool down) override
    {
        Feed(down ? BlueUIInputEvent::Press : BlueUIInputEvent::Release, int(Native(code)), 0, false);
    }
    void SetMouseCodeState(vgui::MouseCode code, vgui::MouseCodeState_t state) override
    {
        Feed(state == vgui::BUTTON_RELEASED        ? BlueUIInputEvent::Release
             : state == vgui::BUTTON_DOUBLECLICKED ? BlueUIInputEvent::DoublePress
                                                   : BlueUIInputEvent::Press,
             int(Native(code)), 0, false);
    }
    void UpdateButtonState(const InputEvent_t &event) override
    {
        if (event.m_nType >= IE_ButtonPressed && event.m_nType <= IE_ButtonDoubleClicked)
            Feed(event.m_nType == IE_ButtonReleased        ? BlueUIInputEvent::Release
                 : event.m_nType == IE_ButtonDoubleClicked ? BlueUIInputEvent::DoublePress
                                                           : BlueUIInputEvent::Press,
                 int(Native(ButtonCode_t(event.m_nData))), 0, false);
    }
} provider;
void __cdecl Event(void *, uint32_t target, BlueUIInputEvent kind, int32_t a, int32_t b)
{
    try
    {
        // UI 输入独立于被游戏禁用的 IInputSystem；宿主快捷键只在这里分发一次。
        // UI input remains live when the game disables IInputSystem; handle accelerators once here.
        if (kind == BlueUIInputEvent::Press && a == VK_ESCAPE && BlueBridge_GameConsoleCommand(4))
        {
            BlueBridge_GameConsoleCommand(2);
            return;
        }
        if (kind == BlueUIInputEvent::Press && a == VK_OEM_3)
        {
            auto* registry = ::BlueBridge_GetCvarInterface();
            auto* enabled = registry ? registry->FindVar("con_enable") : nullptr;
            if (BlueBridge_GameConsoleCommand(4) || !enabled || enabled->GetBool())
            {
                BlueBridge_GameConsoleCommand(0);
                return;
            }
        }
        if (kind == BlueUIInputEvent::Cursor)
        {
            // CursorEntered 必须排在随后同一帧的 MousePressed 前面。
            // Queue CursorEntered before a subsequent MousePressed in the same frame.
            provider.MouseTransitions();
            auto *message = new KeyValues("CursorMoved");
            message->SetInt("xpos", a);
            message->SetInt("ypos", b);
            vguiProvider.PostMessage(target, message, 0, 0);
            return;
        }
        if(kind == BlueUIInputEvent::Character)
        {
            if(BlueBridge_SuppressConsoleCharacter(uint32_t(a)))return;
            Post(target,"KeyTyped","unichar",a);
            return;
        }
        const char *name = kind == BlueUIInputEvent::Press     ? (a < 5 ? "MousePressed" : "KeyCodePressed")
                           : kind == BlueUIInputEvent::Release ? (a < 5 ? "MouseReleased" : "KeyCodeReleased")
                           : kind == BlueUIInputEvent::DoublePress ? "MouseDoublePressed"
                           : kind == BlueUIInputEvent::Typed       ? "KeyCodeTyped"
                                                                   : "MouseWheeled";
        Post(target, name, kind == BlueUIInputEvent::Wheel ? "delta" : "code",
             kind == BlueUIInputEvent::Wheel ? a : int(Source(a)));
    }
    catch (const std::exception &e)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "UI input callback", e.what());
    }
}

static_assert(!std::is_abstract_v<Input>);
} // namespace UIInput
