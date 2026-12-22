#include <FirmwareStart.hpp>
#include <assert.h>

// Runs the loop both drivers use around their first firmware start.
static unsigned run(const int *results, unsigned count, bool goneAfter, unsigned goneAt, int *last) {
    unsigned tries = 0;
    for (;;) {
        assert(tries < count);
        *last = results[tries++];
        if (!FirmwareStart::tryAgain(*last, tries, goneAfter && tries >= goneAt))
            return tries;
    }
}

int main() {
    int last = 0;
    const int good[] = {0};
    assert(run(good, 1, false, 0, &last) == 1 && last == 0);
    const int second[] = {35, 0};
    assert(run(second, 2, false, 0, &last) == 2 && last == 0);
    const int third[] = {35, 5, 0};
    assert(run(third, 3, false, 0, &last) == 3 && last == 0);
    // A card that never starts: three tries in all, and the last error is kept.
    const int never[] = {35, 35, 5, 0};
    assert(run(never, 4, false, 0, &last) == 3 && last == 5);
    // Detached during a try: no further start.
    const int detached[] = {6, 0};
    assert(run(detached, 2, true, 1, &last) == 1 && last == 6);
    static_assert(FirmwareStart::kAliveTimeoutMs >= 2000, "no shorter than iwlwifi's");
    return 0;
}
