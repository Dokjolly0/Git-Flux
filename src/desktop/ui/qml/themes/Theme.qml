pragma Singleton
import QtQuick

// The one FluxTheme of the application. Views use `Theme` (or receive it as `theme`) instead of creating
// their own `FluxTheme {}`: every instance carried ~50 bindings to gfTheme, and buttons, cards and list
// delegates each created one.
FluxTheme {}
