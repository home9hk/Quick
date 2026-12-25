#include "simplify.h"

#include "text.h"

std::u16string Simplifier::convert(const std::u16string& text) {
    constexpr size_t kLongest = 4;  // 對照表中最長的詞
    std::u16string out;
    for (size_t i = 0; i < text.size();) {
        size_t next = i + (text[i] >= 0xD800 && text[i] <= 0xDBFF && i + 1 < text.size() ? 2 : 1);
        std::string_view hit;
        for (size_t n = std::min(kLongest, text.size() - i); n > next - i; --n) {
            hit = findLine(table_, toUtf8(text.substr(i, n)));
            if (!hit.empty()) { next = i + n; break; }
        }
        const std::u16string part = text.substr(i, next - i);
        if (hit.empty() && !previous_.empty()) hit = findLine(table_, toUtf8(previous_ + u'<' + part));
        if (hit.empty()) hit = findLine(table_, toUtf8(part));
        out += hit.empty() ? part : fromUtf8(hit);
        previous_ = text.substr(charStart(text, next), next - charStart(text, next));
        i = next;
    }
    return out;
}
