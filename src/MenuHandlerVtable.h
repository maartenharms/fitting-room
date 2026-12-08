#pragma once
#include "PCH.h"

// A MenuEventHandler this plugin can implement on alandtse's CommonLibSSE-NG
namespace OS::MenuHandlerVtable {
    struct Impl : RE::MenuEventHandler {
        // Declared in the 1.5.97 and 1.6 slot order. Do not reorder.
        virtual bool ProcessKinect(RE::KinectEvent*) { return false; }          // 02
        virtual bool ProcessThumbstick(RE::ThumbstickEvent*) { return false; }  // 03
        virtual bool ProcessMouseMove(RE::MouseMoveEvent*) { return false; }    // 04
        virtual bool ProcessButton(RE::ButtonEvent*) { return false; }          // 05
    };

    // Give a_handler the vtable the running game dispatches through
    const char* Install(Impl* a_handler);
}
