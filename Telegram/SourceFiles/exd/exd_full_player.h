#pragma once

#include "base/basic_types.h"

namespace Window {
class SessionController;
} // namespace Window

namespace Exd::FullPlayer {

void Show(not_null<Window::SessionController*> controller);
void ShowSettingsBox(not_null<Window::SessionController*> controller);

} // namespace Exd::FullPlayer
