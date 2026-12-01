int vex_run(void);

int main(void) {
    const int first = vex_run();
    const int second = vex_run();
    return first == 0 && second == 0 ? 0 : 1;
}
