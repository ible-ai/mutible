// EditPlacement.cpp — see EditPlacement.h.
#include "EditPlacement.h"

namespace EditPlacement {

Placed replace(const std::string &before, const std::string &target,
               const std::string &replacement, bool allowMultiple) {
    Placed p;
    if (!target.empty())
        for (size_t at = before.find(target); at != std::string::npos;
             at = before.find(target, at + target.size()))
            p.found++;
    if (p.found == 0) {
        p.error = "the target is not in the file";
        return p;
    }
    if (p.found > 1 && !allowMultiple) {
        p.error = "the target appears " + std::to_string(p.found) + " times in the file";
        return p;
    }
    p.ok = true;
    size_t pos = 0;
    for (size_t at = before.find(target); at != std::string::npos; at = before.find(target, pos)) {
        p.after.append(before, pos, at - pos);
        p.after += replacement;
        pos = at + target.size();
    }
    p.after.append(before, pos, std::string::npos);
    if (p.found == 1) {
        p.start = before.find(target);
        p.end = p.start + target.size();
    } else {
        p.end = before.size();
    }
    return p;
}

}   // namespace EditPlacement
