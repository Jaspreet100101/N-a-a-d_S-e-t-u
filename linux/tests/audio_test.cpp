#include "audio.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>

void check(bool ok, const char* msg) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", msg); std::exit(1); }
}
int main() {
    std::array<std::int16_t, 4> values{0, 123, -32768, 32767};
    check(naad::peak(values.data(), sizeof(values)) == 32768, "signed full scale");
    check(naad::peak(values.data(), 1) == 0, "incomplete sample");
    naad::TestMicrophone silent(false), tone(true), tone_split(true);
    std::array<std::int16_t, 480> a{}, b{};
    a.fill(123);
    silent.fill(a.data(), a.size());
    check(naad::peak(a.data(), sizeof(a)) == 0, "silence");
    tone.fill(a.data(), a.size());
    tone_split.fill(b.data(), 173);
    tone_split.fill(b.data() + 173, b.size() - 173);
    check(a == b, "phase continuity across callbacks");
    check(naad::peak(a.data(), sizeof(a)) == 3277, "tone level");
    for (std::size_t i = 120; i < a.size(); ++i) check(a[i] == a[i-120], "400 Hz periodicity");
    std::puts("All audio core tests passed.");
}
