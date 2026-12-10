#include "theme.hpp"

namespace vjjjj::shell::theme {

void apply_style() { ImGui::GetStyle() = scaled_style(current()); }

} // namespace vjjjj::shell::theme
