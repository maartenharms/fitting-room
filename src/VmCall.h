#pragma once
#include "PCH.h"

namespace OS::VmCall {
    // A static Papyrus call that answers "no" where the engine's own would crash
    bool Static(
        RE::BSScript::IVirtualMachine*    a_vm,
        const RE::BSFixedString&          a_class,
        const RE::BSFixedString&          a_function,
        RE::BSScript::IFunctionArguments* a_args,
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor>& a_callback);
}  // namespace OS::VmCall
