// Akeno Gaming Hub - the confirmation before content rated 18+ becomes visible.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Default off. Switching it on takes two separate presses within a short time, the second one
// after the player read the age statement; switching it off is immediate. See
// docs/stores/itch.md, "Jugendschutz", for what this can and cannot do under German law.
#pragma once

#include <cstdint>

namespace akeno
{

class AgeGate
{
  public:
    enum class Step
    {
        Off,       // now hidden
        Confirm,   // the statement is shown; press again to confirm
        On,        // confirmed: visible
    };
    static constexpr std::uint64_t kWindowMs = 10000;
    static constexpr const char *kStatement =
        "Inhalte ab 18 einblenden? Drücke erneut zum Bestätigen: Ich bin mindestens 18 Jahre alt. "
        "Für Kinder und Jugendliche bitte die PS5-Kindersicherung nutzen.";

    // One press on the setting while it is `current` (true: visible).
    Step press(bool current, std::uint64_t now_ms)
    {
        if (current)
        {
            armed_ = 0;
            return Step::Off;
        }
        if (armed_ && now_ms >= armed_ && now_ms - armed_ <= kWindowMs && now_ms - armed_ >= 300)
        {
            armed_ = 0;
            return Step::On;
        }
        armed_ = now_ms ? now_ms : 1;
        return Step::Confirm;
    }
    bool armed(std::uint64_t now_ms) const { return armed_ && now_ms - armed_ <= kWindowMs; }

  private:
    std::uint64_t armed_ = 0;
};

} // namespace akeno
