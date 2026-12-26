#include "deck_ui/ui.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <vector>

namespace deck_ui {
namespace {

constexpr uint32_t kRepeatDelayMs = 400;
constexpr uint32_t kRepeatEveryMs = 60;
constexpr Rgb kModeKey{76, 60, 236};  // the Elgato dock's lit Mode key, a violet blue

bool parse_ip(const std::string& s, Ip4& out) {
    unsigned a, b, c, d;
    char tail;
    if (std::sscanf(s.c_str(), "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) != 4) return false;
    if (a > 255 || b > 255 || c > 255 || d > 255) return false;
    out = {static_cast<uint8_t>(a), static_cast<uint8_t>(b), static_cast<uint8_t>(c), static_cast<uint8_t>(d)};
    return true;
}

// Greedy word wrap to `max_w`; words wider than a line are split between characters, preferring a
// break after '.', '-' or ':' (addresses, names), then before a capital ("Network|Deck").
std::vector<std::string> wrap(const std::string& text, const Font& f, int max_w) {
    std::vector<std::string> words, lines;
    std::string w;
    for (char ch : text) {
        if (ch == ' ') {
            if (!w.empty()) words.push_back(w);
            w.clear();
        } else {
            w += ch;
        }
    }
    if (!w.empty()) words.push_back(w);
    std::string line;
    for (std::string word : words) {
        while (Canvas::text_width(f, word) > max_w) {
            size_t cut = 0;
            for (size_t i = 1; i < word.size(); ++i) {
                if (Canvas::text_width(f, word.substr(0, i)) > max_w) break;
                cut = i;
                if (word[i - 1] == '.' || word[i - 1] == '-' || word[i - 1] == ':') cut = i | (1u << 30);
            }
            size_t at = cut & ~(1u << 30);
            // prefer the last punctuation break if there was one in range, else a camelCase one
            // ("Network|Deck")
            bool found = false;
            for (size_t i = at; i > 1; --i)
                if (word[i - 1] == '.' || word[i - 1] == '-' || word[i - 1] == ':') { at = i; found = true; break; }
            for (size_t i = at; !found && i > 1; --i)
                if (std::islower(static_cast<unsigned char>(word[i - 1])) && std::isupper(static_cast<unsigned char>(word[i]))) { at = i; break; }
            if (at == 0) at = 1;
            if (!line.empty()) { lines.push_back(line); line.clear(); }
            lines.push_back(word.substr(0, at));
            word = word.substr(at);
        }
        const std::string next = line.empty() ? word : line + " " + word;
        if (Canvas::text_width(f, next) <= max_w) {
            line = next;
        } else {
            if (!line.empty()) lines.push_back(line);
            line = word;
        }
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

std::vector<std::string> wrap_value(const std::string& v, const Font& f, int max_w) { return wrap(v, f, max_w); }

void centered_lines(Canvas& c, const std::vector<std::string>& lines, const Font& f, int top, int bottom, Rgb col) {
    const int lh = f.line_height();
    int y = top + (bottom - top - static_cast<int>(lines.size()) * lh) / 2;
    for (const auto& l : lines) {
        c.text_centered(f, c.width() / 2, y, l, col);
        y += lh;
    }
}

void label_value(Canvas& c, const std::string& label, const std::string& value, Rgb value_color) {
    const int w = c.width();
    c.text_centered(kSmallFont, w / 2, w / 9, label, color::kLabel);
    const Font& f = Canvas::fit(value, w - 6);
    const Font* use = &f == &kLargeFont ? &kMediumFont : &f;  // values stay at most medium
    // Smaller rather than a word broken in two ("NetworkDec / k"), or more than two lines.
    auto words_fit = [&](const Font& font) {
        size_t at = 0;
        while (at < value.size()) {
            size_t end = value.find(' ', at);
            if (end == std::string::npos) end = value.size();
            if (Canvas::text_width(font, value.substr(at, end - at)) > w - 6) return false;
            at = end + 1;
        }
        return true;
    };
    if (!words_fit(*use)) use = &kSmallFont;
    auto lines = wrap_value(value, *use, w - 6);
    if (lines.size() > 2 && use != &kSmallFont) {
        use = &kSmallFont;
        lines = wrap_value(value, *use, w - 6);
    }
    centered_lines(c, lines, *use, w / 3, w - w / 12, value_color);
}

void pill(Canvas& c, Rgb bg, const std::string& text, const Font& f, Rgb fg) {
    const int w = c.width(), pad = w / 9;
    c.round_rect(pad, pad, w - 2 * pad, w - 2 * pad, w / 6, bg);
    c.text_centered(f, w / 2, (w - f.line_height()) / 2, text, fg);
}

void icon_up(Canvas& c, bool down) {
    const float w = static_cast<float>(c.width());
    pill(c, color::kPanel, "", kSmallFont, color::kWhite);
    const float top = w * 0.34f, bot = w * 0.64f;
    if (down) c.triangle(w * 0.3f, top, w * 0.7f, top, w * 0.5f, bot, color::kWhite);
    else c.triangle(w * 0.3f, bot, w * 0.5f, top, w * 0.7f, bot, color::kWhite);
}

void icon_ok(Canvas& c) {
    const float w = static_cast<float>(c.width());
    pill(c, color::kGreen, "", kSmallFont, color::kWhite);
    c.line(w * 0.30f, w * 0.52f, w * 0.44f, w * 0.66f, w * 0.08f, color::kWhite);
    c.line(w * 0.44f, w * 0.66f, w * 0.71f, w * 0.36f, w * 0.08f, color::kWhite);
}

void icon_cancel(Canvas& c) {
    const float w = static_cast<float>(c.width());
    pill(c, color::kRed, "", kSmallFont, color::kWhite);
    c.line(w * 0.35f, w * 0.35f, w * 0.65f, w * 0.65f, w * 0.08f, color::kWhite);
    c.line(w * 0.65f, w * 0.35f, w * 0.35f, w * 0.65f, w * 0.08f, color::kWhite);
}

// A control: a grey key with a title and, under it, what it does.
void button(Canvas& c, const std::string& title, const std::string& sub, Rgb bg = color::kPanel) {
    const int w = c.width();
    c.round_rect(0, 0, w, w, w / 7, bg);
    const Font& f = Canvas::text_width(kMediumFont, title) <= w - 8 ? kMediumFont : kSmallFont;
    if (sub.empty()) return centered_lines(c, {title}, f, 0, w, color::kWhite);
    const int y = w / 2 - f.line_height() + 2;
    c.text_centered(f, w / 2, y, title, color::kWhite);
    auto lines = wrap(sub, kSmallFont, w - 8);
    int ly = y + f.line_height() + 2;
    for (const auto& l : lines) {
        c.text_centered(kSmallFont, w / 2, ly, l, bg == color::kPanel ? color::kLabel : color::kWhite);
        ly += kSmallFont.line_height();
    }
}

void icon_back(Canvas& c) {
    const float w = static_cast<float>(c.width());
    c.round_rect(0, 0, c.width(), c.width(), c.width() / 7, color::kPanel);
    c.line(w * 0.56f, w * 0.24f, w * 0.40f, w * 0.40f, w * 0.06f, color::kWhite);
    c.line(w * 0.40f, w * 0.40f, w * 0.56f, w * 0.56f, w * 0.06f, color::kWhite);
    c.text_centered(kSmallFont, c.width() / 2, static_cast<int>(w * 0.66f), "Back", color::kLabel);
}

}  // namespace

std::pair<std::string, std::string> ip_parts(const std::string& ip) {
    const size_t first = ip.find('.');
    const size_t second = first == std::string::npos ? first : ip.find('.', first + 1);
    if (second == std::string::npos) return {ip, ""};
    return {ip.substr(0, second + 1), ip.substr(second + 1)};
}

std::string ip_to_string(const Ip4& ip) {
    char b[16];
    std::snprintf(b, sizeof(b), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
    return b;
}

Ui::Ui(const Model& model) : m_(model) {}

void Ui::set_net(const NetInfo& n) {
    net_ = n;
    touch();
}

void Ui::set_hotspot(const Hotspot& h) {
    // The dock has no other network and opened the hotspot itself: show how to set up Wi-Fi.
    if (h.active && !hotspot_.active && net_.link == "Hotspot" && page_ == Page::Network) page_ = Page::Wifi;
    hotspot_ = h;
    touch();
}

void Ui::go(Page p) {
    page_ = p;
    touch();
}

void Ui::prompt(uint32_t id, const std::string& question, uint32_t now_ms) {
    prompt_.active = true;
    prompt_.id = id;
    prompt_.text = question;
    prompt_.since = now_ms;
    held_ = -1;
    touch();
}

void Ui::cancel_prompt(uint32_t id) {
    if (prompt_.active && prompt_.id == id) {
        prompt_.active = false;
        touch();
    }
}

Ip4& Ui::field() { return edit_[field_]; }

// The static editor, pre-filled with the stored static settings and the current address if there is one.
void Ui::open_editor() {
    editor_back_ = page_;
    edit_[0] = net_.ip4;
    edit_[1] = net_.mask;
    edit_[2] = net_.gateway;
    Ip4 now_ip;
    if (parse_ip(net_.ip, now_ip)) edit_[0] = now_ip;
    page_ = Page::Editor;
    field_ = 0;
    octet_ = 0;
}

void Ui::step(int delta) {
    uint8_t& o = field()[octet_];
    o = static_cast<uint8_t>((o + delta + 256) % 256);
    touch();
}

Ui::Slot Ui::slot(int key) const {
    const bool big = m_.cols >= 5;
    if (prompt_.active) {
        return key == m_.keys() - m_.cols ? Slot{Role::Cancel} : key == m_.keys() - 1 ? Slot{Role::Ok} : Slot{};
    }
    // Every page fits the Mini: three keys wide, two rows. Larger decks add to the right.
    const int col = key % m_.cols, row = key / m_.cols;
    auto grid = [&](const Role (&r0)[3], const Role (&r1)[3]) -> Slot {
        if (col < 3 && row == 0) return {r0[col]};
        if (col < 3 && row == 1) return {r1[col]};
        return {};
    };
    switch (page_) {
        case Page::Network:
            // As on the Elgato dock: IP over the first row's first three keys, then Firmware, Mode
            // and Setup under them.
            return grid({Role::IpLabel, Role::IpHead, Role::IpTail}, {Role::Firmware, Role::Mode, Role::Setup});
        case Page::Setup:
            if (!net_.wifi_supported && col == 2) return {};
            return grid({Role::Back, Role::PickEthernet, Role::PickWifi}, {Role::Blank, Role::EthStatus, Role::WifiStatus});
        case Page::Ethernet:
            return grid({Role::Back, Role::Mode, Role::StaticIp}, {Role::Blank, Role::EthStatus, Role::Address});
        case Page::Wifi:
            // The Mini has no fourth column: the address takes the saved network's key while the
            // hotspot is up.
            if (m_.cols >= 4 && key == at(1, 3)) return {Role::HotspotUrl};
            return grid({Role::Back, Role::WifiToggle, m_.cols < 4 && hotspot_.active ? Role::HotspotUrl : Role::SavedNetwork},
                        {Role::Qr, Role::HotspotName, Role::HotspotPassword});
        case Page::Editor:
            break;
    }
    if (big) {
        if (key == 0) return {Role::Field};
        if (key >= 1 && key <= 4) return {Role::Octet, key - 1};
        if (key == 10) return {Role::Cancel};
        if (key == 12) return {Role::Up};
        if (key == 13) return {Role::Down};
        if (key == 14) return {Role::Ok};
        return {};
    }
    if (m_.dials) {
        if (row == 0) return {Role::Octet, col};
        static const Role controls[] = {Role::Cancel, Role::Up, Role::Down, Role::Ok};
        return {controls[col]};
    }
    static const Role kMiniEdit[] = {Role::Field, Role::Octet, Role::Up, Role::Cancel, Role::Ok, Role::Down};
    return key < 6 ? Slot{kMiniEdit[key], octet_} : Slot{};
}

UiEvent Ui::press(const Slot& s, uint32_t now) {
    UiEvent ev;
    if (prompt_.active) {
        if (s.role == Role::Ok || s.role == Role::Cancel) {
            ev.kind = UiEvent::Kind::PromptAnswer;
            ev.prompt_id = prompt_.id;
            ev.yes = s.role == Role::Ok;
            prompt_.active = false;
            touch();
        }
        return ev;
    }
    switch (s.role) {
        case Role::Mode:
            // DHCP -> static needs an address: the editor. Static -> DHCP at once.
            if (net_.dhcp) open_editor();
            else ev.kind = UiEvent::Kind::SetDhcp;
            touch();
            break;
        case Role::Setup:
            go(Page::Setup);
            break;
        case Role::Back:
            if (page_ == Page::Wifi) ev.kind = UiEvent::Kind::CloseHotspot;
            go(page_ == Page::Setup ? Page::Network : Page::Setup);
            break;
        case Role::PickEthernet:
            go(Page::Ethernet);
            break;
        case Role::PickWifi:
            go(Page::Wifi);
            ev.kind = UiEvent::Kind::OpenHotspot;
            break;
        case Role::StaticIp:
            open_editor();
            touch();
            break;
        case Role::WifiToggle:
            ev.kind = UiEvent::Kind::SetWifi;
            ev.yes = !net_.wifi_on;
            break;
        case Role::Octet:
            octet_ = m_.cols >= 4 ? s.arg : (octet_ + 1) % 4;
            touch();
            break;
        case Role::Up:
        case Role::Down:
            step(s.role == Role::Up ? 1 : -1);
            held_since_ = last_repeat_ = now;
            break;
        case Role::Ok:
            if (field_ < 2) {
                ++field_;
                octet_ = 0;
            } else {
                ev.kind = UiEvent::Kind::SetStatic;
                ev.ip = edit_[0];
                ev.mask = edit_[1];
                ev.gateway = edit_[2];
                page_ = editor_back_;
            }
            touch();
            break;
        case Role::Cancel:
            page_ = editor_back_;
            touch();
            break;
        default:
            break;
    }
    return ev;
}

// Only the editor consumes Plus controls. Confirmations always require a key.
void Ui::on_controls(const uint8_t* r, size_t len) {
    if (!m_.dials || prompt_.active || page_ != Page::Editor || len < 9 || r[0] != 1) return;
    if (r[1] == 3 && r[4] <= 1) {
        for (int i = 0; i < m_.dials; ++i) {
            if (!r[5 + i]) continue;
            octet_ = i;
            if (r[4]) step(static_cast<int8_t>(r[5 + i]));
            else touch();
        }
    } else if (r[1] == 2 && len >= 10 && r[4] == 1) {
        const int x = r[6] | (r[7] << 8), y = r[8] | (r[9] << 8);
        if (x < 800 && y < 100) {
            octet_ = x / 200;
            touch();
        }
    }
}

void Ui::render_strip(int dial, Canvas& c) const {
    c.fill(color::kBlack);
    if (prompt_.active) {
        if (dial == 0 || dial == 3)
            c.text_centered(kLargeFont, 100, 38, dial ? "Confirm" : "Cancel", dial ? color::kGreen : color::kRed);
    } else if (page_ == Page::Editor) {
        static const char* names[] = {"IP address", "Subnet mask", "Gateway"};
        c.round_rect(3, 4, 194, 92, 12, dial == octet_ ? color::kBlue : color::kPanel);
        c.text_centered(kMediumFont, 100, 19, names[field_], color::kWhite);
        c.text_centered(kLargeFont, 100, 52, std::to_string(edit_[field_][dial]), color::kWhite);
    } else {
        const char* labels[] = {"Link", "IP address", "Mode", "Firmware"};
        const std::string values[] = {net_.link, net_.ip.empty() ? "-" : net_.ip, net_.dhcp ? "DHCP" : "Static", net_.firmware};
        c.text_centered(kMediumFont, 100, 19, labels[dial], color::kLabel);
        c.text_centered(Canvas::fit(values[dial], 192), 100, 52, values[dial], color::kWhite);
    }
}

UiEvent Ui::on_key(int key, bool down, uint32_t now_ms) {
    const uint64_t corners = (1ull << 0) | (1ull << (m_.cols - 1));
    const bool had_corners = (down_ & corners) == corners;
    if (key >= 0 && key < 64) {
        if (down) down_ |= 1ull << key;
        else down_ &= ~(1ull << key);
    }
    if ((down_ & corners) == corners && !had_corners) {
        corners_since_ = now_ms;
        corners_fired_ = false;
    }
    if (!down) {
        if (key == held_) held_ = -1;
        return {};
    }
    const Slot s = slot(key);
    if (s.role == Role::Up || s.role == Role::Down) held_ = key;
    return press(s, now_ms);
}

UiEvent Ui::on_tick(uint32_t now_ms) {
    UiEvent ev;
    const uint64_t corners = (1ull << 0) | (1ull << (m_.cols - 1));
    if (!prompt_.active && (down_ & corners) == corners && !corners_fired_ && now_ms - corners_since_ >= kResetHoldMs) {
        corners_fired_ = true;
        ev.kind = UiEvent::Kind::FactoryReset;
        return ev;
    }
    if (prompt_.active && now_ms - prompt_.since >= kPromptTimeoutMs) {
        ev.kind = UiEvent::Kind::PromptAnswer;
        ev.prompt_id = prompt_.id;
        ev.yes = false;
        prompt_.active = false;
        touch();
        return ev;
    }
    if (held_ >= 0 && !prompt_.active && now_ms - held_since_ >= kRepeatDelayMs && now_ms - last_repeat_ >= kRepeatEveryMs) {
        const Slot s = slot(held_);
        if (s.role == Role::Up || s.role == Role::Down) {
            step(s.role == Role::Up ? 1 : -1);
            last_repeat_ = now_ms;
        }
    }
    return ev;
}

void Ui::render(int key, Canvas& c) const {
    c.fill(color::kBlack);
    const int k = m_.key_px;
    const bool big = m_.cols >= 5;

    if (prompt_.active) {
        const Slot s = slot(key);
        if (s.role == Role::Ok) return icon_ok(c);
        if (s.role == Role::Cancel) return icon_cancel(c);
        // The question flows key by key over the top row(s), three lines per key, centred on row 0.
        const Font& f = kMediumFont;
        auto lines = wrap(prompt_.text, f, k - 8);
        const int per_key = 3;
        const int chunks = (static_cast<int>(lines.size()) + per_key - 1) / per_key;
        const int text_keys = m_.keys() - m_.cols;
        const int start = chunks <= m_.cols ? (m_.cols - chunks) / 2 : 0;
        const int i = key - start;
        if (key < text_keys && i >= 0 && i < chunks) {
            std::vector<std::string> mine(lines.begin() + i * per_key,
                                          lines.begin() + std::min<int>(static_cast<int>(lines.size()), (i + 1) * per_key));
            centered_lines(c, mine, f, 0, k, color::kWhite);
        }
        return;
    }

    const Slot s = slot(key);
    switch (s.role) {
        case Role::IpLabel:
            centered_lines(c, {"IP"}, kMonoFont, 0, k, color::kWhite);
            break;
        case Role::IpHead:
        case Role::IpTail: {
            // "GETTING" "..." until there is an address, as the Elgato dock does.
            const auto parts = ip_parts(net_.ip);
            const std::string t = net_.ip.empty() ? (s.role == Role::IpHead ? "GETTING" : "...")
                                                  : (s.role == Role::IpHead ? parts.first : parts.second);
            centered_lines(c, {t}, kMonoFont, 0, k, color::kWhite);
            break;
        }
        case Role::Firmware:
            // Top-aligned, as on the Elgato dock.
            c.text_centered(kMonoFont, k / 2, k / 8, "Firmware", color::kWhite);
            c.text_centered(kMonoFont, k / 2, k / 8 + kMonoFont.line_height() + 2, net_.firmware, color::kWhite);
            break;
        case Role::Mode: {
            // A lit key: the whole face blue, the mode on it.
            c.round_rect(0, 0, k, k, k / 7, kModeKey);
            const std::string t = net_.dhcp ? "DHCP" : "Static";
            const Font& f = Canvas::text_width(kLargeFont, t) <= k - 8 ? kLargeFont : kMediumFont;
            centered_lines(c, {"Mode:", t}, f, 0, k, color::kWhite);
            break;
        }
        case Role::Setup:
            centered_lines(c, {"Setup"}, kLargeFont, 0, k, color::kWhite);
            break;
        case Role::Back:
            icon_back(c);
            break;
        case Role::PickEthernet:
            button(c, "Ethernet", "IP address");
            break;
        case Role::PickWifi:
            button(c, "Wi-Fi", "Join a network");
            break;
        case Role::EthStatus: {
            const bool cable = net_.link == "Ethernet";
            label_value(c, "Ethernet", cable ? "Connected" : "No cable", cable ? color::kGreen : color::kLabel);
            break;
        }
        case Role::WifiStatus: {
            const bool on_wifi = net_.link == "Wi-Fi";
            const std::string v = !net_.wifi_on ? "Off" : net_.wifi_ssid.empty() ? "Not set up" : net_.wifi_ssid;
            label_value(c, on_wifi ? "Wi-Fi joined" : "Wi-Fi", v, on_wifi ? color::kGreen : color::kWhite);
            break;
        }
        case Role::StaticIp:
            button(c, "Static IP", net_.dhcp ? "Set an address" : "Change it");
            break;
        case Role::Address:
            if (net_.link == "Ethernet") label_value(c, "Address", net_.ip.empty() ? "Waiting" : net_.ip, color::kWhite);
            break;
        case Role::WifiToggle:
            button(c, net_.wifi_on ? "Wi-Fi On" : "Wi-Fi Off", net_.wifi_on ? "Press to turn off" : "Press to turn on",
                   net_.wifi_on ? kModeKey : color::kPanel);
            break;
        case Role::SavedNetwork:
            label_value(c, net_.link == "Wi-Fi" ? "Joined" : "Saved", net_.wifi_ssid.empty() ? "None" : net_.wifi_ssid,
                        net_.link == "Wi-Fi" ? color::kGreen : color::kWhite);
            break;
        case Role::Qr:
            if (hotspot_.active)
                c.qr(hotspot_.password.empty() ? "WIFI:T:nopass;S:" + hotspot_.ssid + ";;"
                                               : "WIFI:T:WPA;S:" + hotspot_.ssid + ";P:" + hotspot_.password + ";;",
                     0, 0, k);
            break;
        case Role::HotspotName:
            if (hotspot_.active) label_value(c, "1. Join", hotspot_.ssid, color::kWhite);
            else if (!net_.wifi_on) centered_lines(c, wrap("Turn Wi-Fi on first", kSmallFont, k - 8), kSmallFont, 0, k, color::kLabel);
            else centered_lines(c, {"Starting", "hotspot..."}, kSmallFont, 0, k, color::kLabel);
            break;
        case Role::HotspotPassword:
            if (hotspot_.active) label_value(c, "Password", hotspot_.password.empty() ? "None" : hotspot_.password, color::kWhite);
            break;
        case Role::HotspotUrl:
            if (hotspot_.active) label_value(c, "2. Open", hotspot_.url, color::kWhite);
            break;
        case Role::Field: {
            static const char* kNames[] = {"IP", "Mask", "Gateway"};
            c.text_centered(kSmallFont, k / 2, 8, "Static", color::kLabel);
            c.text_centered(Canvas::fit(kNames[field_], k - 6), k / 2, k / 2 - 12, kNames[field_], color::kWhite);
            char step_txt[32];
            if (big) std::snprintf(step_txt, sizeof(step_txt), "%d / 3", field_ + 1);
            else std::snprintf(step_txt, sizeof(step_txt), "%d/3  .%d", field_ + 1, octet_ + 1);
            c.text_centered(kSmallFont, k / 2, k - 20, step_txt, color::kLabel);
            break;
        }
        case Role::Octet: {
            const int i = m_.cols >= 4 ? s.arg : octet_;
            const bool sel = i == octet_;
            pill(c, sel ? color::kBlue : color::kPanel, std::to_string(edit_[field_][i]), kLargeFont, color::kWhite);
            break;
        }
        case Role::Up:
            icon_up(c, false);
            break;
        case Role::Down:
            icon_up(c, true);
            break;
        case Role::Ok:
            icon_ok(c);
            break;
        case Role::Cancel:
            icon_cancel(c);
            break;
        case Role::Blank:
            break;
    }
}

}  // namespace deck_ui
