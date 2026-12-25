#pragma once

struct UnitStruct;

// Click an owned factory while it is being built to use TA's ordinary build
// menu early. Boxes, hotkeys and filters never select it, and a unit being
// built inside a factory is never selectable. Construction and production
// remain native engine behavior.
namespace FactoryPrequeue
{
    void Install();
    void Shutdown();
    // An unfinished factory that a click may select, or that already was.
    bool CanSelect(UnitStruct* unit);
}
