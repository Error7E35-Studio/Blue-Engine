// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "../Engine/ECS/BlueECS.h"
#include <cstdio>

int main()
{
    Blue::ECS::Registry world;
    const auto stale = world.Create();
    world.Emplace<int>(stale, 1);
    world.Clear();
    const auto fresh = world.Create();
    world.Emplace<int>(fresh, 2);
    if (world.IsAlive(stale) || world.TryGet<int>(stale)) return 1;
    const auto second = world.Create();
    world.Emplace<int>(second, 3);
    int visits = 0;
    world.Each<int>([&](auto e, int&) {
        ++visits;
        if (e == fresh) world.Remove<int>(second);
    });
    if (visits != 1) return 2;
    world.Emplace<int>(second, 3);
    visits = 0;
    world.Each<int>([&](auto e, int&) {
        ++visits;
        if (e == fresh) {
            world.Destroy(second);
            world.Emplace<int>(world.Create(), 4);
        }
    });
    if (visits != 1) return 3;
    world.Each<int>([&](auto, int&) { world.Clear(); });
    if (world.EntityCount() || world.ComponentCount<int>()) return 4;
    std::puts("ECS lifecycle and mutation regressions passed");
}
