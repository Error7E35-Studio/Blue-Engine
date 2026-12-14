// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 原生 UI 输入状态机：上下文、焦点约束、捕获、命中测试和真实平台事件。
// Native UI input state machine: contexts, focus constraints, capture, hit testing and real platform events.
#include "BlueUIInputAPI.h"
#include "BlueUIHitAPI.h"
#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <thread>
#include <vector>
namespace
{
using R = BlueUIResult;
struct Context
{
    BlueUIInputState state{0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0};
    std::array<std::array<uint8_t, BLUE_PLATFORM_BUTTONS>, 5> buttons{};
};
struct Input
{
    std::thread::id owner = std::this_thread::get_id();
    const BlueUICoreAPI *core;
    void *tree;
    const BluePlatformInputAPI *platform;
    BluePlatformInputContext platformContext = 0;
    BlueUIInputCallback callback;
    void *user;
    std::map<uint32_t, Context> contexts{{UINT32_MAX, Context{}}};
    uint32_t next = 1, active = UINT32_MAX;
    bool polling = false;
    BlueUIHitResolver resolver = nullptr;
    void* resolverUser = nullptr;
    Context &Current()
    {
        return contexts.at(active);
    }
    bool Exists(uint32_t id)
    {
        BlueUIPanelState s{};
        return id && core->Read(tree, id, &s) == R::Ok;
    }
    bool Within(uint32_t id, uint32_t ancestor)
    {
        if (!ancestor)
            return true;
        for (uint32_t depth = 0; id && depth < 65536; ++depth)
        {
            if (id == ancestor)
                return true;
            BlueUIPanelState s{};
            if (core->Read(tree, id, &s) != R::Ok)
                return false;
            id = s.parent;
        }
        return false;
    }
    bool Allowed(uint32_t id, bool mouse)
    {
        if (!id)
            return false;
        const auto state = Current().state;
        for (uint32_t p = id; p;)
        {
            BlueUIPanelState s{};
            if (core->Read(tree, p, &s) != R::Ok)
                return false;
            if ((s.flags & (BlueUIVisible | BlueUIEnabled)) != (BlueUIVisible | BlueUIEnabled))
                return false;
            if (p == id && !(s.flags & (mouse ? BlueUIMouse : BlueUIKeyboard)))
                return false;
            p = s.parent;
        }
        if (!Within(id, state.modal) || !Within(id, state.root))
            return false;
        return !state.subtree || Within(id, state.subtree) == bool(state.restrictSubtree);
    }
    uint32_t Hit(uint32_t id, int32_t x, int32_t y, uint32_t depth = 0)
    {
        if (!depth && resolver)
        {
            const auto target = resolver(resolverUser,id,x,y);
            return Allowed(target,true) ? target : 0;
        }
        if (depth > 1024 || !id)
            return 0;
        BlueUIPanelState s{};
        if (core->Read(tree, id, &s) != R::Ok ||
            (s.flags & (BlueUIVisible | BlueUIEnabled)) != (BlueUIVisible | BlueUIEnabled))
            return 0;
        int32_t ax = 0, ay = 0;
        BlueUIRect clip{};
        uint32_t visible = 0;
        if (core->Geometry(tree, id, &ax, &ay, &clip, &visible) != R::Ok || !visible || x < clip.left ||
            y < clip.top || x >= clip.right || y >= clip.bottom)
            return 0;
        uint32_t count = 0;
        core->Children(tree, id, nullptr, 0, &count);
        std::vector<uint32_t> children(count);
        if (count && core->Children(tree, id, children.data(), count, &count) != R::Ok)
            return 0;
        for (auto it = children.rbegin(); it != children.rend(); ++it)
            if (auto target = Hit(*it, x, y, depth + 1))
                return target;
        return Allowed(id, true) && x >= ax && y >= ay && int64_t(x) < int64_t(ax) + s.width &&
                       int64_t(y) < int64_t(ay) + s.height
                   ? id
                   : 0;
    }
    uint32_t Send(BlueUIInputEvent event, int32_t a, int32_t b, bool notify)
    {
        auto &c = Current();
        auto &s = c.state;
        const bool mouse = event == BlueUIInputEvent::Cursor || event == BlueUIInputEvent::Wheel ||
                           (a >= 0 && a < 5 &&
                            (event == BlueUIInputEvent::Press || event == BlueUIInputEvent::Release ||
                             event == BlueUIInputEvent::DoublePress));
        if (event == BlueUIInputEvent::Cursor)
        {
            s.x = a;
            s.y = b;
            s.mouseOver = Hit(s.root, a, b);
        }
        else if (event != BlueUIInputEvent::Wheel && event != BlueUIInputEvent::Character)
        {
            if (a < 0 || a >= BLUE_PLATFORM_BUTTONS)
                return 0;
            const auto key = uint32_t(a);
            if (event == BlueUIInputEvent::Press || event == BlueUIInputEvent::DoublePress)
            {
                if (!c.buttons[0][key])
                    c.buttons[1][key] = 1;
                c.buttons[0][key] = 1;
                if (event == BlueUIInputEvent::DoublePress)
                    c.buttons[3][key] = 1;
            }
            else if (event == BlueUIInputEvent::Release)
            {
                if (c.buttons[0][key])
                    c.buttons[2][key] = 1;
                c.buttons[0][key] = 0;
            }
            else if (event == BlueUIInputEvent::Typed)
                c.buttons[4][key] = 1;
        }
        // 没有叶控件焦点时，键盘交给输入根，保留宿主快捷键的分发。
        // Without leaf focus, dispatch keys to the input root so host accelerators still work.
        uint32_t target = mouse ? (s.capture ? s.capture : s.mouseOver) : (s.focus ? s.focus : s.root);
        if (!Allowed(target, mouse))
            target = 0;
        // 不持有上下文引用跨越回调：控件可以在消息中切换上下文。
        // Do not retain context references across callbacks; controls may switch contexts.
        // 未命中控件的键盘输入仍交给宿主处理全局快捷键；目标 0 不投递控件消息。
        // Unclaimed keyboard input still reaches host accelerators; target 0 has no widget recipient.
        if (notify && (target || !mouse))
            callback(user, target, event, a, b);
        return target;
    }
};
template <class F> R Use(void *pointer, F fn)
{
    if (!pointer)
        return R::InvalidArgument;
    auto &i = *static_cast<Input *>(pointer);
    if (i.owner != std::this_thread::get_id())
        return R::WrongThread;
    try
    {
        return fn(i);
    }
    catch (...)
    {
        return R::Failed;
    }
}
R __cdecl Create(const BlueUICoreAPI *core, void *tree, const BluePlatformInputAPI *platform,
                 BlueUIInputCallback callback, void *user, void **output)
{
    if (!core || !tree || !platform || !callback || !output)
        return R::InvalidArgument;
    *output = nullptr;
    try
    {
        auto i = std::make_unique<Input>();
        i->core = core;
        i->tree = tree;
        i->platform = platform;
        i->callback = callback;
        i->user = user;
        if (platform->Create(&i->platformContext) != BlueEntityResult::Ok)
            return R::Failed;
        if (platform->Attach(i->platformContext, platform->HostWindow()) != BlueEntityResult::Ok ||
            platform->MessagePump(i->platformContext, 0) != BlueEntityResult::Ok)
        {
            platform->Destroy(i->platformContext);
            return R::Failed;
        }
        *output = i.release();
        return R::Ok;
    }
    catch (...)
    {
        return R::Failed;
    }
}
R __cdecl Destroy(void *pointer)
{
    if (!pointer)
        return R::InvalidArgument;
    auto *i = static_cast<Input *>(pointer);
    if (i->owner != std::this_thread::get_id())
        return R::WrongThread;
    if (i->polling)
        return R::Busy;
    i->platform->Destroy(i->platformContext);
    delete i;
    return R::Ok;
}
R __cdecl Read(void *pointer, BlueUIInputState *state)
{
    return Use(pointer, [&](Input &i) {
        if (!state)
            return R::InvalidArgument;
        *state = i.Current().state;
        return R::Ok;
    });
}
R __cdecl Set(void *pointer, BlueUIInputField field, uint32_t value)
{
    return Use(pointer, [&](Input &i) {
        auto &s = i.Current().state;
        if (field != BlueUIInputField::RestrictSubtree && field != BlueUIInputField::Cursor && value &&
            !i.Exists(value))
            return R::InvalidHandle;
        switch (field)
        {
        case BlueUIInputField::Root:
            s.root = value;
            break;
        case BlueUIInputField::MouseOver:
            s.mouseOver = value;
            break;
        case BlueUIInputField::Capture:
            s.capture = value;
            break;
        case BlueUIInputField::Focus:
            s.focus = value;
            break;
        case BlueUIInputField::Modal:
            s.modal = value;
            break;
        case BlueUIInputField::Subtree:
            s.subtree = value;
            break;
        case BlueUIInputField::Listener:
            s.listener = value;
            break;
        case BlueUIInputField::RestrictSubtree:
            if (value > 1)
                return R::InvalidArgument;
            s.restrictSubtree = value;
            break;
        case BlueUIInputField::Cursor:
            if (value > 13)
                return R::InvalidArgument;
            s.cursor = value;
            break;
        default:
            return R::InvalidArgument;
        }
        if (s.focus && !i.Allowed(s.focus, false))
            s.focus = 0;
        if (s.capture && !i.Allowed(s.capture, true))
            s.capture = 0;
        return R::Ok;
    });
}
R __cdecl ContextOp(void *pointer, uint32_t operation, uint32_t *id, uint32_t root)
{
    return Use(pointer, [&](Input &i) {
        if (!id || operation > 3)
            return R::InvalidArgument;
        if (operation == 0)
        {
            if (i.next == UINT32_MAX)
                return R::Failed;
            const auto n = i.next++;
            i.contexts.emplace(n, Context{});
            *id = n;
            return R::Ok;
        }
        auto it = i.contexts.find(*id);
        if (it == i.contexts.end())
            return R::InvalidHandle;
        if (operation == 1)
        {
            if (*id == UINT32_MAX)
                return R::InvalidArgument;
            if (i.active == *id)
                i.active = UINT32_MAX;
            i.contexts.erase(it);
        }
        else if (operation == 2)
        {
            if (root && !i.Exists(root))
                return R::InvalidHandle;
            it->second.state.root = root;
        }
        else
            i.active = *id;
        return R::Ok;
    });
}
R __cdecl Deleted(void *pointer, uint32_t id)
{
    return Use(pointer, [&](Input &i) {
        for (auto &[key, c] : i.contexts)
        {
            auto &s = c.state;
            for (auto *field :
                 {&s.root, &s.mouseOver, &s.capture, &s.focus, &s.modal, &s.subtree, &s.listener})
                if (*field == id)
                    *field = 0;
        }
        return R::Ok;
    });
}
R __cdecl Hit(void *pointer, uint32_t root, int32_t x, int32_t y, uint32_t *output)
{
    return Use(pointer, [&](Input &i) {
        if (!output)
            return R::InvalidArgument;
        *output = i.Hit(root, x, y);
        return R::Ok;
    });
}
R __cdecl Feed(void *pointer, BlueUIInputEvent event, int32_t a, int32_t b, uint32_t notify, uint32_t *target)
{
    return Use(pointer, [&](Input &i) {
        if (!target || notify > 1 || uint32_t(event) > uint32_t(BlueUIInputEvent::Character))
            return R::InvalidArgument;
        *target = i.Send(event, a, b, notify != 0);
        return R::Ok;
    });
}
R __cdecl Button(void *pointer, uint32_t key, BlueUIInputQuery query, uint32_t *output)
{
    return Use(pointer, [&](Input &i) {
        if (key >= BLUE_PLATFORM_BUTTONS || uint32_t(query) > 4 || !output)
            return R::InvalidArgument;
        *output = i.Current().buttons[uint32_t(query)][key];
        return R::Ok;
    });
}
R __cdecl Poll(void *pointer)
{
    return Use(pointer, [&](Input &i) {
        if (i.polling)
            return R::Busy;
        i.polling = true;
        struct Reset
        {
            bool &value;
            ~Reset()
            {
                value = false;
            }
        } reset{i.polling};
        for (auto &[id, c] : i.contexts)
            for (unsigned n = 1; n < 5; ++n)
                c.buttons[n].fill(0);
        if (i.platform->Poll(i.platformContext) != BlueEntityResult::Ok)
            return R::Failed;
        BluePlatformInputState state{};
        state.size = sizeof(state);
        if (i.platform->Read(i.platformContext, &state) != BlueEntityResult::Ok)
            return R::Failed;
        uint32_t count = 0;
        const auto query = i.platform->Events(i.platformContext, nullptr, 0, &count);
        if (query != BlueEntityResult::Ok && query != BlueEntityResult::BufferTooSmall)
            return R::Failed;
        std::vector<BluePlatformEvent> events(count);
        if (count &&
            i.platform->Events(i.platformContext, events.data(), count, &count) != BlueEntityResult::Ok)
            return R::Failed;
        // 即使鼠标不动，窗口打开/关闭和布局变化也会改变命中的控件。
        // Opening/closing panels and layout changes can retarget a stationary pointer.
        const auto old = i.Current().state;
        const bool hasCursorEvents = std::any_of(events.begin(), events.end(), [](const auto& event) {
            return event.kind == BLUE_INPUT_ANALOG && event.code == 2;
        });
        i.Send(BlueUIInputEvent::Cursor, hasCursorEvents ? old.x : state.analog[0],
                hasCursorEvents ? old.y : state.analog[1], true);
        for (const auto &e : events)
        {
            if (e.kind == BLUE_INPUT_ANALOG && e.code == 2)
            {
                // 使用队列中的坐标顺序，不能拿帧末坐标解释帧初的按下事件。
                // Preserve queued cursor order; do not route early presses using end-of-frame coordinates.
                i.Send(BlueUIInputEvent::Cursor, e.value, e.delta, true);
                continue;
            }
            if (e.kind == BLUE_INPUT_TEXT)
            {
                if (e.code > 0 && e.code <= 0xffff)
                    i.Send(BlueUIInputEvent::Character,e.code,0,true);
                continue;
            }
            if (e.kind == BLUE_INPUT_REPEAT)
            {
                i.Send(BlueUIInputEvent::Typed,e.code,0,true);
                continue;
            }
            if (e.kind == BLUE_INPUT_PRESS || e.kind == BLUE_INPUT_RELEASE || e.kind == BLUE_INPUT_DOUBLE)
            {
                // 原生平台使用 VK；鼠标保留 0..4 的独立 UI 编码，键盘 VK 从 16 起。
                // Platform events use VK; independent UI mouse codes occupy 0..4, keyboard VK starts at 16.
                int key = e.code;
                if (key == 1)
                    key = 0;
                else if (key == 2)
                    key = 1;
                else if (key == 4)
                    key = 2;
                else if (key == 5)
                    key = 3;
                else if (key == 6)
                    key = 4;
                if (e.code == 256 || e.code == 257)
                {
                    if (e.kind == BLUE_INPUT_PRESS)
                        i.Send(BlueUIInputEvent::Wheel, e.code == 256 ? 1 : -1, 0, true);
                    continue;
                }
                i.Send(e.kind == BLUE_INPUT_PRESS     ? BlueUIInputEvent::Press
                       : e.kind == BLUE_INPUT_RELEASE ? BlueUIInputEvent::Release
                                                      : BlueUIInputEvent::DoublePress,
                       key, 0, true);
                // SDK 将物理按下与导航/Enter 等 KeyCodeTyped 分开处理。
                // SDK distinguishes physical presses from navigation/Enter KeyCodeTyped messages.
                if (e.kind == BLUE_INPUT_PRESS && key >= 5)
                    i.Send(BlueUIInputEvent::Typed,key,0,true);
            }
        }
        return R::Ok;
    });
}
const BlueUIInputAPI api{1,         sizeof(api), Create, Destroy, Read,   Set,
                         ContextOp, Deleted,     Hit,    Feed,    Button, Poll};
} // namespace
extern "C" __declspec(dllexport)
const BlueUIInputAPI *__cdecl BlueVGUI_GetInputAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}

namespace {
R __cdecl SetHitResolver(void* pointer,BlueUIHitResolver resolver,void* user)
{
    return Use(pointer,[&](Input& input){input.resolver=resolver;input.resolverUser=user;return R::Ok;});
}
const BlueUIHitAPI hitAPI{1,sizeof(BlueUIHitAPI),SetHitResolver};
}
extern "C" __declspec(dllexport) const BlueUIHitAPI* __cdecl BlueVGUI_GetHitAPI(uint32_t version,uint32_t size)
{
    return version==1 && size==sizeof(hitAPI)?&hitAPI:nullptr;
}
