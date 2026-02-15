#include <stdio.h>
#include <stdlib.h>

int target_func(int a, int b) {
    int result = 0;
    if (a > b) {
        result = a + b;
    } else if (a == b) {
        result = a * 2;
    } else {
        result = b - a;
    }
    for (int i = 0; i < 3; i++) {
        result = result ^ (result << 1);
    }
    return result & 0xFF;
}

int main(int argc, char *argv[]) {
    int a = argc > 1 ? atoi(argv[1]) : 10;
    int b = argc > 2 ? atoi(argv[2]) : 20;
    printf("result = %d\n", target_func(a, b));
    return 0;
}
