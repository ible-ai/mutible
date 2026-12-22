// AcpModes.cpp — see AcpModes.h.
#include "AcpModes.h"

#include <cctype>

namespace Acp {

namespace {

std::string lower(std::string s) {
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

const ConfigOption *modeOption(const Conversation &c) {
    for (const ConfigOption &o : c.configOptions())
        if (o.category == "mode" && !o.options.empty()) return &o;
    return nullptr;
}

}  // namespace

std::string Picker::nameOf(const std::string &value) const {
    const Choice *c = choice(value);
    return c ? c->name : value;
}

const Choice *Picker::choice(const std::string &value) const {
    for (const Choice &c : choices)
        if (c.id == value) return &c;
    return nullptr;
}

bool Picker::asks(const Choice &mode) const {
    for (const std::string &id : actedUnasked)
        if (id == mode.id) return false;
    for (const std::string &id : foreseenUnasked)
        if (id == mode.id) return false;
    return modeAsks(mode);
}

bool modeAsks(const Choice &mode) {
    const std::string id = lower(mode.id);
    bool known = false;
    for (const char *w : {"default", "normal", "ask", "plan", "manual", "read-only", "read_only",
                          "readonly"})
        known = known || id == w;
    if (!known) return false;
    const std::string said = lower(mode.name + " " + mode.description);
    for (const char *w : {"without", "approve", "auto", "accept", "bypass", "skip", "yolo",
                          "never ask", "not ask", "n't ask", "no prompt", "unattended"})
        if (said.find(w) != std::string::npos) return false;
    return true;
}

std::vector<Picker> pickersOf(const Conversation &c) {
    std::vector<Picker> out;
    auto finish = [&](Picker p) {
        p.currentName = p.current.empty() ? "Unknown" : p.nameOf(p.current);
        if (p.isMode) {
            const Choice *on = p.choice(p.current);
            p.standsOut = !on || !modeAsks(*on);
        }
        out.push_back(std::move(p));
    };
    const ConfigOption *mode = modeOption(c);
    if (!c.modes().empty()) {
        Picker p;
        p.id = p.category = "mode";
        p.name = "Mode";
        p.isMode = p.fromModes = true;
        p.current = c.currentMode();
        p.choices = c.modes();
        finish(std::move(p));
    } else if (mode) {
        Picker p;
        p.id = mode->id;
        p.category = mode->category;
        p.name = mode->name.empty() ? "Mode" : mode->name;
        p.isMode = true;
        p.current = mode->current;
        p.choices = mode->options;
        finish(std::move(p));
    }
    for (const ConfigOption &o : c.configOptions()) {
        if (o.category == "mode" || o.type != "select" || o.options.empty()) continue;
        Picker p;
        p.id = o.id;
        p.category = o.category;
        p.name = o.name.empty() ? o.id : o.name;
        p.current = o.current;
        p.choices = o.options;
        finish(std::move(p));
    }
    return out;
}

std::string nextValue(const Picker &p, const std::string &value) {
    if (p.choices.empty()) return "";
    for (size_t i = 0; i < p.choices.size(); ++i)
        if (p.choices[i].id == value) return p.choices[(i + 1) % p.choices.size()].id;
    return p.choices[0].id;
}

std::string modeOf(const Conversation &c) {
    if (!c.modes().empty()) return c.currentMode();
    const ConfigOption *o = modeOption(c);
    return o ? o->current : "";
}

}  // namespace Acp
