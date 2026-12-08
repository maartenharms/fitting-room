#pragma once

// Fitting Room's button on Menu Studio's action bar - the floating strip MS draws over its bubbled menus
namespace OS::MenuStudioCompat {
    void Register();

    // Show or hide the button to match the Seamstone gate, and call it wherever that answer can change: at load, and
    // whenever the player's inventory moves
    void RefreshVisibility();

    // Redraw the tile's charge meter from the stone's current level
    void RefreshCharge();
}  // namespace OS::MenuStudioCompat
