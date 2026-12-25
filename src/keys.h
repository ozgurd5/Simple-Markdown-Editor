#pragma once
#include <array>
#include <cstdint>
#include <string>

#include "commands.h"

// The keys of the program: one for each command, and they are fixed.

enum KeyWith : uint8_t { WithCtrl = 1, WithShift = 2, WithAlt = 4 };

struct Key {
    uint8_t code;  // Windows' virtual key
    uint8_t with;
    bool operator==(const Key&) const = default;
};

struct Action {
    const wchar_t* label;
    int command;
    Key key;
};
extern const std::array<Action, 19> kActions;

// The command of what was pressed, 0 when it is nobody's key. The number pad counts as the keys it stands for, and plus as plus
// wherever this keyboard has it.
int commandFor(unsigned code, bool ctrl, bool shift, bool alt);
// Whether holding a key down does its work again and again. The rest happens once.
bool repeats(int command);
// The key of a command as people read it, empty for one that has none.
std::wstring shownKey(int command);
