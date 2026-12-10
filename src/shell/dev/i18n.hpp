#pragma once
// GUI language (ADR-041). The GUI is written in English; tr() swaps a label for its translation
// when another language is active. Untranslated labels stay English. Pure CPU: no ImGui context,
// no Win32 (unit-tested in tests/shell).

#include <span>
#include <string>
#include <string_view>

namespace vjjjj::shell::i18n {

enum class Language { English, Japanese };

void set_language(Language l);
[[nodiscard]] Language language();
[[nodiscard]] const char* language_code(Language l);              // "en", "ja" (preference file)
[[nodiscard]] Language language_from_code(std::string_view code); // unknown -> English

// `en` must be a string with static storage (a literal): results are cached by its address.
// A "##id" suffix is kept as it is, so ImGui IDs do not change with the language. A label
// without a translation is returned unchanged.
[[nodiscard]] const char* tr(const char* en);

// Title for a dockable panel: "<translated>###<English name>", so the window ID (and with it every
// saved layout) is the same in every language.
[[nodiscard]] const char* panel_title(const char* name);
// The ImGui window name to look a panel up by (DockBuilder, FindWindowByName): "###<name>".
[[nodiscard]] std::string panel_window(const char* name);

// Saved layouts from before ADR-041 name panel windows by their bare English name. This rewrites
// "[Window][<name>]" sections and dock-node "Selected=0x..." ids to the "###<name>" form.
// Idempotent; other text is unchanged.
[[nodiscard]] std::string migrate_layout(std::string ini, std::span<const char* const> panel_names);

struct Entry {
    const char* en;
    const char* ja;
};
[[nodiscard]] std::span<const Entry> japanese(); // the table (tests)

} // namespace vjjjj::shell::i18n
