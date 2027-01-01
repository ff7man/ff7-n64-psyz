#include <ctype.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    int c;
    int prev_nonspace = 0;
    int in_line_comment = 0;
    int in_block_comment = 0;
    int in_string = 0;
    int in_char = 0;
    int escape = 0;

    while ((c = getchar()) != EOF) {
        if (in_line_comment) {
            putchar(c);
            if (c == '\n') in_line_comment = 0;
            continue;
        }
        if (in_block_comment) {
            putchar(c);
            if (c == '*') {
                int n = getchar();
                if (n == '/') {
                    putchar('/');
                    in_block_comment = 0;
                } else if (n != EOF) {
                    ungetc(n, stdin);
                }
            }
            continue;
        }
        if (in_string) {
            putchar(c);
            if (escape) escape = 0;
            else if (c == '\\') escape = 1;
            else if (c == '"') in_string = 0;
            continue;
        }
        if (in_char) {
            putchar(c);
            if (escape) escape = 0;
            else if (c == '\\') escape = 1;
            else if (c == '\'') in_char = 0;
            continue;
        }

        if (c == '/') {
            int n = getchar();
            if (n == '/') {
                putchar('/');
                putchar('/');
                in_line_comment = 1;
                continue;
            }
            if (n == '*') {
                putchar('/');
                putchar('*');
                in_block_comment = 1;
                continue;
            }
            if (n != EOF) ungetc(n, stdin);
        } else if (c == '"') {
            putchar(c);
            in_string = 1;
            continue;
        } else if (c == '\'') {
            putchar(c);
            in_char = 1;
            continue;
        }

        if (c == '0' && prev_nonspace == ')') {
            char buf[16];
            int len = 0;
            buf[len++] = (char)c;
            for (int i = 0; i < 9; i++) {
                int n = getchar();
                if (n == EOF) break;
                buf[len++] = (char)n;
            }
            buf[len] = '\0';
            if (len == 10 &&
                (buf[1] == 'x' || buf[1] == 'X') &&
                buf[2] == '1' &&
                (buf[3] == 'f' || buf[3] == 'F') &&
                buf[4] == '8' && buf[5] == '0' && buf[6] == '0' &&
                (buf[7] >= '0' && buf[7] <= '3') &&
                isxdigit((unsigned char)buf[8]) &&
                isxdigit((unsigned char)buf[9])) {
                int next = getchar();
                if (!isalnum(next) && next != '_') {
                    if (next != EOF) ungetc(next, stdin);
                    printf("((void*)((u8*)g_N64PsxScratchpad+0x%c%c%c))",
                           buf[7], buf[8], buf[9]);
                    prev_nonspace = ')';
                    continue;
                }
                if (next != EOF) ungetc(next, stdin);
            }
            fwrite(buf, 1, (size_t)len, stdout);
            prev_nonspace = buf[len - 1];
            continue;
        }

        putchar(c);
        if (!isspace(c)) {
            prev_nonspace = c;
        }
    }
    return 0;
}
