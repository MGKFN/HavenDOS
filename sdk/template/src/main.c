/* A first HavenDOS app: a counter that remembers. Everything an app can
   do is in sdk/include/haven.h. */
#include <haven.h>
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    hv_input in;
    int n = 0;

    FILE *f = fopen("count.txt", "r");
    if (f) {
        char line[20];
        if (fgets(line, sizeof line, f)) n = atoi(line);
        fclose(f);
    }
    while (hv_frame(&in)) {                     /* 0 once the window is closed */
        hv_theme t = hv_get_theme();
        int w = hv_width();

        hv_clear(t.bg);
        hv_text_center(0, 40, w, "Hello, HavenDOS", 32, 1, t.text, t.bg);
        char line[40];
        snprintf(line, sizeof line, n == 1 ? "%d click" : "%d clicks", n);
        hv_text_center(0, 90, w, line, 0, 0, t.muted, t.bg);

        if (hv_button(w / 2 - 70, 130, 140, 38, "Click me", 1) || in.key == ' ') {
            n++;
            f = fopen("count.txt", "w");
            if (f) { fprintf(f, "%d\n", n); fclose(f); }
        }
    }
    return 0;
}
