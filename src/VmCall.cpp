#include "VmCall.h"

namespace OS::VmCall {
    namespace {
        [[nodiscard]] bool HasStatic(const RE::BSScript::ObjectTypeInfo* a_type,
                                     const RE::BSFixedString& a_function) {
            if (!a_type ||
                a_type->linkedValid !=
                    RE::BSScript::ObjectTypeInfo::LinkValidState::kLinkedValid) {
                return false;
            }
            const auto* const iter  = a_type->GetGlobalFuncIter();
            const auto        count = a_type->GetNumGlobalFuncs();
            if (!iter) {
                return false;
            }
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto& fn = iter[i].func;
                if (fn && fn->GetName() == a_function) {
                    return true;
                }
            }
            return false;
        }
    }  // namespace

    bool Static(
        RE::BSScript::IVirtualMachine*    a_vm,
        const RE::BSFixedString&          a_class,
        const RE::BSFixedString&          a_function,
        RE::BSScript::IFunctionArguments* a_args,
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor>& a_callback) {
        if (!a_vm) {
            delete a_args;
            return false;
        }

        RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> type;
        if (!a_vm->GetScriptObjectType(a_class, type) || !type) {
            spdlog::debug("VmCall: no script class '{}'; {} not called.",
                          a_class.c_str(), a_function.c_str());
            delete a_args;
            return false;
        }

        if (!HasStatic(type.get(), a_function)) {
            spdlog::warn(
                "VmCall: '{}' has no static {}, so the call is dropped. The mod is older than needed",
                a_class.c_str(), a_function.c_str());
            delete a_args;
            return false;
        }

        return a_vm->DispatchStaticCall(a_class, a_function, a_args,
                                        a_callback);
    }
}  // namespace OS::VmCall
