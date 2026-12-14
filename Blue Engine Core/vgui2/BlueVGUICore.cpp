// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 面板树、计时器与消息队列由 Blue 实现；SDK 对象只存在于 Bridge。
// Blue owns the hierarchy, timers and message queue; SDK objects remain in Bridge.
#include "BlueUIAPI.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace
{
constexpr uint32_t DefaultContext = UINT32_MAX;
std::atomic<BlueUIFactory> factory{nullptr};
struct Panel
{
    BlueUIPanelState state{};
    std::vector<uint32_t> children;
    uint32_t sibling = 0;
    BlueUIAnchor ownAnchor = BlueUIAnchor::TopLeft, targetAnchor = BlueUIAnchor::TopLeft;
    uint32_t popupOptions = 0;
    std::wstring title;
    uint64_t geometryRevision=0;
    int32_t geometryX=0,geometryY=0;
    int64_t absoluteX=0,absoluteY=0;
    BlueUIRect geometryClip{};
    uint32_t geometryVisible=0;
};
struct Tick
{
    uint32_t panel;
    int32_t interval;
    double next;
};
struct Message
{
    uint32_t target, from;
    uint64_t token, sequence;
    double due;
};
struct Core
{
    std::thread::id owner = std::this_thread::get_id();
    BlueUICallback callback;
    void *user;
    // 高频状态/布局查询按句柄散列；绘制顺序仍由独立 children 顺序维护。
    // Hash frequent state/layout lookups by handle; the separate children order still owns draw order.
    std::unordered_map<uint32_t, std::shared_ptr<Panel>> panels;
    // Bounded direct lookup for ordinary handles. Canonical ownership and
    // enumeration remain in panels; very large IDs use the existing map.
    std::vector<std::shared_ptr<Panel>> panelLookup;
    std::map<uint32_t, uint32_t> contexts{{DefaultContext, 0}};
    std::vector<Tick> ticks;
    std::vector<Message> messages;
    std::vector<uint32_t> deleting;
    uint32_t nextPanel = 1, nextContext = 1, active = DefaultContext;
    uint64_t sequence = 0;
    uint64_t geometryRevision = 1;
    int32_t width = 1280, height = 720;
    double time = 0;
    bool pumping = false, closing = false;
    BlueUIResult Check() const
    {
        return owner == std::this_thread::get_id() ? BlueUIResult::Ok : BlueUIResult::WrongThread;
    }
    std::shared_ptr<Panel> Find(uint32_t id) const
    {
        if (id < panelLookup.size() && panelLookup[id]) return panelLookup[id];
        auto it = panels.find(id);
        return it == panels.end() ? nullptr : it->second;
    }
    // Queries without callbacks cannot erase panels while inspecting them.
    // Keep Find's shared ownership for paths that can reenter client code.
    const Panel *Inspect(uint32_t id) const
    {
        if (id < panelLookup.size() && panelLookup[id]) return panelLookup[id].get();
        const auto it = panels.find(id);
        return it == panels.end() ? nullptr : it->second.get();
    }
    void Remember(uint32_t id, const std::shared_ptr<Panel> &panel)
    {
        if (id >= 65536) return;
        try {
            if (id >= panelLookup.size()) panelLookup.resize(size_t(id) + 1);
        } catch (const std::bad_alloc &) { return; } // The canonical map remains usable.
        panelLookup[id] = panel;
    }
    void Emit(uint32_t panel, BlueUIEvent event, uint64_t a = 0, uint64_t b = 0)
    {
        callback(user, panel, event, a, b);
    }
    void Sort(uint32_t parent)
    {
        auto p = Find(parent);
        if (!p)
            return;
        std::stable_sort(p->children.begin(), p->children.end(), [&](uint32_t a, uint32_t b) {
            const auto sa = Find(a), sb = Find(b);
            if (!sa || !sb)
                return bool(sb);
            const bool ta = (sa->state.flags & BlueUITopmost) != 0,
                       tb = (sb->state.flags & BlueUITopmost) != 0;
            return ta != tb ? ta < tb : sa->state.z < sb->state.z;
        });
    }
};
// API 不让异常穿越 DLL 边界；面板回调可以重入，但不得抛出异常。
// No exception crosses the DLL boundary. Panel callbacks may reenter but must not throw.
template <class F> BlueUIResult Call(void *value, F fn)
{
    if (!value)
        return BlueUIResult::InvalidArgument;
    auto &c = *static_cast<Core *>(value);
    if (c.Check() != BlueUIResult::Ok)
        return BlueUIResult::WrongThread;
    if (c.closing)
        return BlueUIResult::Busy;
    try
    {
        return fn(c);
    }
    catch (...)
    {
        return BlueUIResult::Failed;
    }
}
BlueUIResult __cdecl Create(BlueUICallback callback, void *user, void **result)
{
    if (!callback || !result)
        return BlueUIResult::InvalidArgument;
    *result = nullptr;
    try
    {
        auto c = std::make_unique<Core>();
        c->callback = callback;
        c->user = user;
        *result = c.release();
        return BlueUIResult::Ok;
    }
    catch (...)
    {
        return BlueUIResult::Failed;
    }
}
BlueUIResult __cdecl Destroy(void *value)
{
    if (!value)
        return BlueUIResult::InvalidArgument;
    auto *c = static_cast<Core *>(value);
    if (c->Check() != BlueUIResult::Ok)
        return BlueUIResult::WrongThread;
    if (c->pumping || c->closing)
        return BlueUIResult::Busy;
    c->closing = true;
    for (auto m : c->messages)
        c->Emit(m.target, BlueUIEvent::DropMessage, m.token);
    delete c;
    return BlueUIResult::Ok;
}
BlueUIResult __cdecl Allocate(void *value, uint32_t *result)
{
    return Call(value, [&](Core &c) {
        if (!result)
            return BlueUIResult::InvalidArgument;
        if (c.nextPanel == UINT32_MAX)
            return BlueUIResult::Failed;
        auto p = std::make_shared<Panel>();
        p->state.id = c.nextPanel++;
        p->state.flags = BlueUIVisible | BlueUIEnabled | BlueUIMouse | BlueUIKeyboard;
        c.panels.emplace(p->state.id, p);
        c.Remember(p->state.id,p);
        ++c.geometryRevision;
        *result = p->state.id;
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl Free(void *value, uint32_t id)
{
    return Call(value, [&](Core &c) {
        auto p = c.Find(id);
        if (!p)
            return BlueUIResult::InvalidHandle;
        ++c.geometryRevision;
        if (auto parent = c.Find(p->state.parent))
            std::erase(parent->children, id);
        for (auto child : p->children)
            if (auto q = c.Find(child))
                q->state.parent = 0;
        c.panels.erase(id);
        // Clear before callbacks can query/recreate controls. Local p retains
        // the same lifetime across callbacks as the original Free path.
        if (id < c.panelLookup.size()) c.panelLookup[id].reset();
        for (auto &[key, other] : c.panels)
            if (other->sibling == id)
                other->sibling = 0;
        std::erase_if(c.ticks, [&](const Tick &t) { return t.panel == id; });
        std::vector<Message> dropped;
        std::erase_if(c.messages, [&](const Message &m) {
            if (m.target != id)
                return false;
            dropped.push_back(m);
            return true;
        });
        for (auto &[context, root] : c.contexts)
            if (root == id)
                root = 0;
        for (auto m : dropped)
            c.Emit(id, BlueUIEvent::DropMessage, m.token);
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl Read(void *value, uint32_t id, BlueUIPanelState *result)
{
    return Call(value, [&](Core &c) {
        if (!result)
            return BlueUIResult::InvalidArgument;
        const auto *p = c.Inspect(id);
        if (!p)
            return BlueUIResult::InvalidHandle;
        *result = p->state;
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl Change(void *value, uint32_t id, BlueUIChange op, const BlueUIPanelState *input)
{
    return Call(value, [&](Core &c) {
        if (!input)
            return BlueUIResult::InvalidArgument;
        const auto s = *input;
        auto p = c.Find(id);
        if (!p)
            return BlueUIResult::InvalidHandle;
        auto &d = p->state;
        const bool geometryChanged=
            (op==BlueUIChange::Position&&(d.x!=s.x||d.y!=s.y))||
            (op==BlueUIChange::Size&&(d.width!=(std::max)(d.minimumWidth,s.width)||d.height!=(std::max)(d.minimumHeight,s.height)))||
            (op==BlueUIChange::MinimumSize&&(d.minimumWidth!=s.minimumWidth||d.minimumHeight!=s.minimumHeight))||
            (op==BlueUIChange::Parent&&d.parent!=s.parent)||
            (op==BlueUIChange::Flags&&((d.flags^s.flags)&(BlueUIVisible|BlueUIMinimized|BlueUIPopup)))||
            (op==BlueUIChange::Insets&&(d.insets.left!=s.insets.left||d.insets.top!=s.insets.top||d.insets.right!=s.insets.right||d.insets.bottom!=s.insets.bottom));
        if(geometryChanged)++c.geometryRevision;
        switch (op)
        {
        case BlueUIChange::Position:
            d.x = s.x;
            d.y = s.y;
            break;
        case BlueUIChange::Size:
        case BlueUIChange::MinimumSize: {
            const auto oldW = d.width, oldH = d.height;
            if (op == BlueUIChange::MinimumSize)
            {
                d.minimumWidth = (std::max)(0, s.minimumWidth);
                d.minimumHeight = (std::max)(0, s.minimumHeight);
            }
            d.width = (std::max)(d.minimumWidth, op == BlueUIChange::Size ? s.width : d.width);
            d.height = (std::max)(d.minimumHeight, op == BlueUIChange::Size ? s.height : d.height);
            if (oldW != d.width || oldH != d.height)
                c.Emit(id, BlueUIEvent::SizeChanged, d.width, d.height);
            break;
        }
        case BlueUIChange::Insets:
            d.insets = s.insets;
            break;
        case BlueUIChange::Flags: {
            // 仅置顶位影响排序；重绘、可见性和焦点变化不应重排兄弟节点。
            // Only topmost changes affect sorting; repaint/visibility/focus flags do not.
            const bool reorder = ((d.flags ^ s.flags) & BlueUITopmost) != 0;
            d.flags = s.flags;
            if (reorder) c.Sort(d.parent);
            break;
        }
        case BlueUIChange::Z:
            d.z = s.z;
            c.Sort(d.parent);
            break;
        case BlueUIChange::Parent: {
            if (s.parent == d.parent)
                break;
            if (s.parent && !c.Find(s.parent))
                return BlueUIResult::InvalidHandle;
            for (auto q = c.Find(s.parent); q; q = c.Find(q->state.parent))
                if (q->state.id == id)
                    return BlueUIResult::InvalidArgument;
            if (auto q = c.Find(d.parent))
                std::erase(q->children, id);
            d.parent = s.parent;
            if (auto q = c.Find(d.parent))
            {
                q->children.push_back(id);
                c.Sort(d.parent);
                c.Emit(d.parent, BlueUIEvent::ChildAdded, id);
            }
            break;
        }
        case BlueUIChange::Front:
        case BlueUIChange::Back:
            if (auto q = c.Find(d.parent))
            {
                std::erase(q->children, id);
                if (op == BlueUIChange::Front)
                    q->children.push_back(id);
                else
                    q->children.insert(q->children.begin(), id);
                c.Sort(d.parent);
            }
            break;
        default:
            return BlueUIResult::InvalidArgument;
        }
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl Children(void *value, uint32_t id, uint32_t *result, uint32_t capacity, uint32_t *count)
{
    return Call(value, [&](Core &c) {
        if (!count || (!result && capacity))
            return BlueUIResult::InvalidArgument;
        const auto *p = c.Inspect(id);
        if (!p)
            return BlueUIResult::InvalidHandle;
        *count = uint32_t(p->children.size());
        if (capacity < *count)
            return BlueUIResult::InvalidArgument;
        std::copy(p->children.begin(), p->children.end(), result);
        return BlueUIResult::Ok;
    });
}
int32_t ClampCoordinate(int64_t n)
{
    return int32_t((std::clamp)(n, int64_t(INT32_MIN), int64_t(INT32_MAX)));
}
BlueUIResult __cdecl Geometry(void *value, uint32_t id, int32_t *x, int32_t *y, BlueUIRect *clip,
                              uint32_t *visible)
{
    return Call(value, [&](Core &c) {
        if(!x||!y||!clip||!visible)return BlueUIResult::InvalidArgument;
        auto requested=c.Find(id);if(!requested)return BlueUIResult::InvalidHandle;
        std::set<uint32_t> visiting;
        const auto anchor=[](const Panel &p,BlueUIAnchor point){
            const int64_t w=p.state.width,h=p.state.height;
            switch(point){
            case BlueUIAnchor::TopLeft:return std::pair<int64_t,int64_t>{0,0};
            case BlueUIAnchor::TopRight:return std::pair<int64_t,int64_t>{w,0};
            case BlueUIAnchor::BottomLeft:return std::pair<int64_t,int64_t>{0,h};
            case BlueUIAnchor::BottomRight:return std::pair<int64_t,int64_t>{w,h};
            case BlueUIAnchor::Top:return std::pair<int64_t,int64_t>{w/2,0};
            case BlueUIAnchor::Right:return std::pair<int64_t,int64_t>{w,h/2};
            case BlueUIAnchor::Bottom:return std::pair<int64_t,int64_t>{w/2,h};
            default:return std::pair<int64_t,int64_t>{0,h/2};
            }
        };
        // Solve each ancestor/sibling once per geometry generation. Descendants
        // reuse that result even when another branch animates every frame.
        const auto solve=[&](auto &&self,const std::shared_ptr<Panel> &p)->bool{
            if(p->geometryRevision==c.geometryRevision)return true;
            if(visiting.size()>1024||!visiting.insert(p->state.id).second)return false;
            auto parent=c.Find(p->state.parent),sibling=c.Find(p->sibling);
            if(parent&&!self(self,parent))return false;
            int64_t ax=parent?parent->absoluteX:0,ay=parent?parent->absoluteY:0;
            auto bounds=parent?parent->geometryClip:BlueUIRect{0,0,c.width,c.height};
            uint32_t shown=parent?parent->geometryVisible:1;
            if(p->state.flags&BlueUIPopup){ax=ay=0;bounds={0,0,c.width,c.height};}
            else if(sibling&&sibling->state.parent==p->state.parent){
                if(!self(self,sibling))return false;
                const auto target=anchor(*sibling,p->targetAnchor),own=anchor(*p,p->ownAnchor);
                ax=sibling->absoluteX+target.first-own.first;ay=sibling->absoluteY+target.second-own.second;
            }
            ax+=p->state.x;ay+=p->state.y;
            shown=shown&&bool(p->state.flags&BlueUIVisible)&&!(p->state.flags&BlueUIMinimized);
            bounds.left=(std::max)(bounds.left,ClampCoordinate(ax));bounds.top=(std::max)(bounds.top,ClampCoordinate(ay));
            bounds.right=(std::min)(bounds.right,ClampCoordinate(ax+p->state.width));bounds.bottom=(std::min)(bounds.bottom,ClampCoordinate(ay+p->state.height));
            bounds.right=(std::max)(bounds.right,bounds.left);bounds.bottom=(std::max)(bounds.bottom,bounds.top);
            if(!shown)bounds.right=bounds.left,bounds.bottom=bounds.top;
            p->absoluteX=ax;p->absoluteY=ay;p->geometryX=ClampCoordinate(ax);p->geometryY=ClampCoordinate(ay);
            p->geometryClip=bounds;p->geometryVisible=shown;p->geometryRevision=c.geometryRevision;
            visiting.erase(p->state.id);return true;
        };
        if(!solve(solve,requested))return BlueUIResult::InvalidArgument;
        *x=requested->geometryX;*y=requested->geometryY;*clip=requested->geometryClip;*visible=requested->geometryVisible;
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl Viewport(void *value, uint32_t w, uint32_t h)
{
    return Call(value, [&](Core &c) {
        if (!w || !h || w > 65535 || h > 65535)
            return BlueUIResult::InvalidArgument;
        if(c.width!=int32_t(w)||c.height!=int32_t(h))++c.geometryRevision;
        c.width = int32_t(w);
        c.height = int32_t(h);
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl SetTick(void *value, uint32_t id, int32_t interval, uint32_t head)
{
    return Call(value, [&](Core &c) {
        if (!c.Find(id))
            return BlueUIResult::InvalidHandle;
        std::erase_if(c.ticks, [&](const Tick &t) { return t.panel == id; });
        if (interval >= 0)
        {
            Tick t{id, interval, c.time + interval / 1000.0};
            if (head)
                c.ticks.insert(c.ticks.begin(), t);
            else
                c.ticks.push_back(t);
        }
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl Post(void *value, uint32_t id, uint64_t token, uint32_t from, double delay)
{
    return Call(value, [&](Core &c) {
        if (!std::isfinite(delay) || delay < 0 || !token)
            return BlueUIResult::InvalidArgument;
        if (!c.Find(id))
            return BlueUIResult::InvalidHandle;
        c.messages.push_back({id, from, token, c.sequence++, c.time + delay});
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl DeleteLater(void *value, uint32_t id)
{
    return Call(value, [&](Core &c) {
        if (!c.Find(id))
            return BlueUIResult::InvalidHandle;
        if (std::find(c.deleting.begin(), c.deleting.end(), id) == c.deleting.end())
            c.deleting.push_back(id);
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl RunFrame(void *value, double now)
{
    return Call(value, [&](Core &c) {
        if (!std::isfinite(now) || now < c.time)
            return BlueUIResult::InvalidArgument;
        if (c.pumping)
            return BlueUIResult::Busy;
        c.pumping = true;
        struct Guard
        {
            bool &flag;
            ~Guard()
            {
                flag = false;
            }
        } guard{c.pumping};
        c.time = now;
        // 立即消息在本帧继续分发，让屏幕变更先通知完整子树，再进行 scheme/layout。
        // Drain newly posted immediate messages this frame before scheme/layout traversal.
        // 有限预算防止互相发消息的控件卡死；超出的消息和延迟消息留在队列中。
        // A finite budget prevents message cycles from hanging; excess/delayed work stays queued.
        size_t dispatched = 0;
        const auto dispatchDue = [&] {
            while (dispatched < 4096)
            {
                std::vector<Message> ready;
                const size_t remaining = 4096 - dispatched;
                std::erase_if(c.messages, [&](const Message& message) {
                    if (message.due > now || ready.size() >= remaining) return false;
                    ready.push_back(message);
                    return true;
                });
                if (ready.empty()) break;
                std::stable_sort(ready.begin(), ready.end(), [](const Message& a, const Message& b) {
                    return a.due != b.due ? a.due < b.due : a.sequence < b.sequence;
                });
                dispatched += ready.size();
                for (const auto& message : ready)
                    c.Emit(message.target, c.Find(message.target) ? BlueUIEvent::Message : BlueUIEvent::DropMessage,
                        message.token, message.from);
            }
        };
        dispatchDue();
        auto ticks = c.ticks;
        for (auto t : ticks)
        {
            auto it = std::find_if(c.ticks.begin(), c.ticks.end(),
                                   [&](const Tick &current) { return current.panel == t.panel; });
            if (it != c.ticks.end() && it->next <= now && c.Find(t.panel))
            {
                it->next = now + it->interval / 1000.0;
                c.Emit(t.panel, BlueUIEvent::Tick);
            }
        }
        dispatchDue();
        auto deleting = std::move(c.deleting);
        c.deleting.clear();
        for (auto id : deleting)
            if (c.Find(id))
                c.Emit(id, BlueUIEvent::Delete);
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl Context(void *value, uint32_t operation, uint32_t *id, uint32_t root)
{
    return Call(value, [&](Core &c) {
        if (!id)
            return BlueUIResult::InvalidArgument;
        if (operation == 0)
        {
            if (c.nextContext == DefaultContext)
                return BlueUIResult::Failed;
            *id = c.nextContext++;
            c.contexts.emplace(*id, 0);
            return BlueUIResult::Ok;
        }
        auto it = c.contexts.find(*id);
        if (it == c.contexts.end())
            return BlueUIResult::InvalidHandle;
        switch (operation)
        {
        case 1:
            if (*id == DefaultContext)
                return BlueUIResult::InvalidArgument;
            c.contexts.erase(it);
            if (c.active == *id)
                c.active = DefaultContext;
            break;
        case 2:
            if (root && !c.Find(root))
                return BlueUIResult::InvalidHandle;
            it->second = root;
            break;
        case 3:
            c.active = *id;
            break;
        default:
            return BlueUIResult::InvalidArgument;
        }
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl SetFactory(BlueUIFactory value)
{
    factory.store(value);
    return BlueUIResult::Ok;
}
const BlueUICoreAPI api{1,         sizeof(BlueUICoreAPI),
                        Create,    Destroy,
                        Allocate,  Free,
                        Read,      Change,
                        Children,  Geometry,
                        Viewport,  SetTick,
                        Post,      DeleteLater,
                        RunFrame,  Context,
                        SetFactory};
BlueUIResult __cdecl Pin(void *value, uint32_t id, uint32_t sibling, BlueUIAnchor own, BlueUIAnchor target)
{
    return Call(value, [&](Core &c) {
        auto p = c.Find(id);
        if (!p)
            return BlueUIResult::InvalidHandle;
        if (uint32_t(own) > 7 || uint32_t(target) > 7 || sibling == id)
            return BlueUIResult::InvalidArgument;
        if (sibling)
        {
            auto other = c.Find(sibling);
            if (!other)
                return BlueUIResult::InvalidHandle;
            if (other->state.parent != p->state.parent)
                return BlueUIResult::InvalidArgument;
            for (auto cursor = other; cursor; cursor = c.Find(cursor->sibling))
                if (cursor->state.id == id)
                    return BlueUIResult::InvalidArgument;
        }
        if(p->sibling!=sibling||p->ownAnchor!=own||p->targetAnchor!=target)++c.geometryRevision;
        p->sibling = sibling;
        p->ownAnchor = own;
        p->targetAnchor = target;
        return BlueUIResult::Ok;
    });
}
const BlueUILayoutAPI layout{1, sizeof(layout), Pin};
BlueUIResult __cdecl PopupOptions(void *value, uint32_t id, uint32_t mask, uint32_t flags)
{
    return Call(value, [&](Core &c) {
        if ((mask | flags) & ~7u)
            return BlueUIResult::InvalidArgument;
        auto p = c.Find(id);
        if (!p)
            return BlueUIResult::InvalidHandle;
        p->popupOptions = (p->popupOptions & ~mask) | (flags & mask);
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl ReadPopupOptions(void *value, uint32_t id, uint32_t *output)
{
    return Call(value, [&](Core &c) {
        if (!output)
            return BlueUIResult::InvalidArgument;
        auto p = c.Find(id);
        if (!p)
            return BlueUIResult::InvalidHandle;
        *output = p->popupOptions;
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl PopupSetTitle(void *value, uint32_t id, const wchar_t *title)
{
    return Call(value, [&](Core &c) {
        if (!title || wcslen(title) > 32767)
            return BlueUIResult::InvalidArgument;
        auto p = c.Find(id);
        if (!p)
            return BlueUIResult::InvalidHandle;
        p->title = title;
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl PopupTitle(void *value, uint32_t id, wchar_t *out, uint32_t capacity, uint32_t *required)
{
    return Call(value, [&](Core &c) {
        if (!required || (!out && capacity))
            return BlueUIResult::InvalidArgument;
        auto p = c.Find(id);
        if (!p)
            return BlueUIResult::InvalidHandle;
        *required = uint32_t(p->title.size() + 1);
        if (!out && !capacity)
            return BlueUIResult::Ok;
        if (capacity < *required)
        {
            if (capacity)
                *out = 0;
            return BlueUIResult::InvalidArgument;
        }
        std::copy(p->title.begin(), p->title.end(), out);
        out[p->title.size()] = 0;
        return BlueUIResult::Ok;
    });
}
const BlueUIPopupAPI popups{1, sizeof(popups), PopupOptions, ReadPopupOptions, PopupSetTitle, PopupTitle};
} // namespace
extern "C" __declspec(dllexport)
const BlueUIPopupAPI *__cdecl BlueVGUI_GetPopupAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(popups) ? &popups : nullptr;
}
extern "C" __declspec(dllexport)
const BlueUILayoutAPI *__cdecl BlueVGUI_GetLayoutAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(layout) ? &layout : nullptr;
}
extern "C" __declspec(dllexport) const BlueUICoreAPI *__cdecl BlueVGUI_GetAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}
extern "C" __declspec(dllexport) void *__cdecl CreateInterface(const char *name, int *code)
{
    auto fn = factory.load();
    if (!name || !fn)
    {
        if (code)
            *code = 1;
        return nullptr;
    }
    return fn(name, code);
}
