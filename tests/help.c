/* HELP: OCT- and OCT+ tapped together open the instructions on the screen, OCT+ and OCT- page through
 * them, and both together close them. Opening must not move the octave, and the long hold of the
 * same two buttons still turns the USB port into a host. Run by tests/run_tests.sh. */
#include <stdio.h>
#include <string.h>
#include "../core/internal.h"
#include "../core/h1.h"

static uint32_t ms;
static int fails, checks, host = -1;

#define CHECK(c, what) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s (help %d, octave %d)\n", __LINE__, what, ui_help(), st.octave); } } while (0)

static void usb(int on) { host = on; }

static void go(int msec)
{
    static int32_t out[512];
    int blocks = msec * 441 / 2560 + 1, i;
    for (i = 0; i < blocks; i++) {
        h1_render(out, 256);
        if (i % 3 == 0)
            h1_frame(ms += 17);
    }
}

static void tap(int b) { h1_button(b, 1); go(60); h1_button(b, 0); go(60); }
static void both(int msec, int first)            /* the two OCT buttons together, first one first */
{
    int second = first == H1_BTN_OCTDN ? H1_BTN_OCTUP : H1_BTN_OCTDN;
    h1_button(first, 1);
    go(40);
    h1_button(second, 1);
    go(msec);
    h1_button(second, 0);
    go(20);
    h1_button(first, 0);
    go(60);
}

int main(void)
{
    int i, pages;

    h1_init(44100);
    h1_usb_host_fn(usb);
    go(600);

    CHECK(ui_help() < 0, "no help at power on");
    both(120, H1_BTN_OCTDN);
    CHECK(ui_help() == 0, "both OCT open help on its first page");
    CHECK(st.octave == 0, "and leave the octave alone");

    tap(H1_BTN_OCTUP);
    CHECK(ui_help() == 1, "OCT+ turns to the next page");
    CHECK(st.octave == 0, "without moving the octave");
    tap(H1_BTN_OCTDN);
    CHECK(ui_help() == 0, "OCT- turns back");
    tap(H1_BTN_OCTDN);
    pages = ui_help() + 1;
    CHECK(pages == 6, "OCT- on the first page goes round to the last of six");
    tap(H1_BTN_OCTUP);
    CHECK(ui_help() == 0, "and OCT+ on the last goes round to the first");
    for (i = 0; i < pages; i++)
        tap(H1_BTN_OCTUP);
    CHECK(ui_help() == 0, "once through every page");

    tap(H1_BTN_OCTUP);
    both(120, H1_BTN_OCTUP);
    CHECK(ui_help() < 0, "both again close it, from any page");
    CHECK(st.octave == 0, "octave still where it was");

    tap(H1_BTN_OCTUP);
    CHECK(st.octave == 1, "closed, OCT+ is the octave again");
    both(120, H1_BTN_OCTDN);
    CHECK(ui_help() == 0 && st.octave == 1, "opened from another octave, which is kept");
    both(120, H1_BTN_OCTDN);
    CHECK(ui_help() < 0 && st.octave == 1, "closed, still kept");

    both(120, H1_BTN_OCTDN);
    tap(H1_BTN_HOME);
    CHECK(ui_help() < 0 && h1_page() == 0, "HOME closes it");
    both(120, H1_BTN_OCTDN);
    tap(H1_BTN_FX);
    CHECK(ui_help() < 0 && h1_page() != 0, "another button closes it and does its own job");
    tap(H1_BTN_HOME);

    both(1400, H1_BTN_OCTDN);
    CHECK(host == 1 && h1_usb_host() == 1, "held a second, the two are still the USB host");
    CHECK(ui_help() < 0, "and that hold opens no help");
    CHECK(st.octave == 1, "nor moves the octave");
    both(1400, H1_BTN_OCTDN);
    CHECK(host == 0, "held again, back to the computer");

    h1_button(H1_BTN_PLAY, 1);                   /* the layers: OCT is theirs while PLAY is held */
    go(400);
    both(120, H1_BTN_OCTDN);
    h1_button(H1_BTN_PLAY, 0);
    go(60);
    CHECK(ui_help() < 0, "no help while PLAY is held");

    printf("help: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
