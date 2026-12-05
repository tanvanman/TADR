#pragma once

struct UnitStruct;

// Allow an owned factory under construction to use TA's ordinary selection
// and build menu. Construction and production remain native engine behavior.
namespace FactoryPrequeue
{
    void Install();
    void Shutdown();
    bool CanSelect(UnitStruct* unit);
}
