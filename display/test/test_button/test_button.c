/* Host tests for the push button's debounce (components/display_ui/debounce.c).
 * pio test -e native. GPL-3.0-or-later. */
#include <unity.h>

#include "../../components/display_ui/debounce.c"

void setUp(void) {}
void tearDown(void) {}

/* Feeds `pressed` every `step` ms from *t for `ms` ms; the presses seen. */
static int feed(debounce_t *d, uint32_t *t, bool pressed, uint32_t ms, uint32_t step) {
    int n = 0;
    for (uint32_t i = 0; i < ms; i += step, *t += step) n += debounce_poll(d, pressed, *t);
    return n;
}

static void test_clean_press(void) {
    debounce_t d = {0};
    uint32_t t = 1000;
    TEST_ASSERT_EQUAL(0, feed(&d, &t, false, 100, 8));
    TEST_ASSERT_EQUAL(1, feed(&d, &t, true, 200, 8)); /* once, held or not */
    TEST_ASSERT_EQUAL(0, feed(&d, &t, false, 100, 8));
    TEST_ASSERT_EQUAL(1, feed(&d, &t, true, 100, 8));
}

static void test_bounce(void) {
    debounce_t d = {0};
    uint32_t t = 0;
    feed(&d, &t, false, 50, 8);
    int n = 0;
    for (int i = 0; i < 6; i++) { /* contact bounce: 2 ms each way, polled at 1 ms */
        n += feed(&d, &t, true, 2, 1);
        n += feed(&d, &t, false, 2, 1);
    }
    n += feed(&d, &t, true, 100, 1);
    TEST_ASSERT_EQUAL(1, n);
    /* release bounce: no second press */
    n = 0;
    for (int i = 0; i < 6; i++) {
        n += feed(&d, &t, false, 2, 1);
        n += feed(&d, &t, true, 2, 1);
    }
    n += feed(&d, &t, false, 100, 1);
    TEST_ASSERT_EQUAL(0, n);
}

static void test_short_glitch(void) {
    debounce_t d = {0};
    uint32_t t = 0;
    feed(&d, &t, false, 50, 8);
    TEST_ASSERT_EQUAL(0, feed(&d, &t, true, DEBOUNCE_MS - 8, 8));
    TEST_ASSERT_EQUAL(0, feed(&d, &t, false, 100, 8));
}

static void test_held_at_start(void) {
    debounce_t d = {0};
    uint32_t t = 0;
    TEST_ASSERT_EQUAL(0, feed(&d, &t, true, 200, 8));
    TEST_ASSERT_EQUAL(0, feed(&d, &t, false, 100, 8));
    TEST_ASSERT_EQUAL(1, feed(&d, &t, true, 100, 8));
}

static void test_slow_poll_and_wrap(void) {
    debounce_t d = {0};
    uint32_t t = 0xFFFFFF00u; /* now_ms wraps */
    feed(&d, &t, false, 100, 25);
    TEST_ASSERT_EQUAL(1, feed(&d, &t, true, 200, 25)); /* a 25 ms UI loop */
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_clean_press);
    RUN_TEST(test_bounce);
    RUN_TEST(test_short_glitch);
    RUN_TEST(test_held_at_start);
    RUN_TEST(test_slow_poll_and_wrap);
    return UNITY_END();
}
