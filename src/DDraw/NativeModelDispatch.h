#pragma once
#include <Windows.h>
namespace NativeModelDispatch
{
    template<class Stack>void ReturnCall(Stack* state,unsigned argumentBytes)
    {state->rtnAddr_Pvoid=*reinterpret_cast<void**>(state->Esp);state->Esp+=argumentBytes+4;}
    template<class Stack>void SkipPiece(Stack* state,const void* continuation)
    {state->Esp+=28;state->rtnAddr_Pvoid=const_cast<void*>(continuation);}
    template<class Stack>void SkipCall(Stack* state,unsigned argumentBytes,const void* continuation)
    {state->Esp+=argumentBytes;state->rtnAddr_Pvoid=const_cast<void*>(continuation);}
}
