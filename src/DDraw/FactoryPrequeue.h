#pragma once

struct UnitStruct;
struct UnitOrdersStruct;

// Use TA's ordinary menus for unfinished factories and their current products.
// Construction and production remain native engine behavior.
namespace FactoryPrequeue
{
    void Install();
    void Shutdown();
    bool CanSelect(UnitStruct* unit);
    // A factory product retains its native protected GetBuilt order. Native
    // immediate stance/toggle orders may temporarily precede it in the queue.
    UnitOrdersStruct* GetFactoryProductOrder(UnitStruct* unit, bool allowCompleted = false);
    bool IsFactoryProduct(UnitStruct* unit, bool allowCompleted = false);
}
