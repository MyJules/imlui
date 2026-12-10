// Imports both modules: each defines its own file-local Entry, distinct entities.
import entry_a;
import entry_b;
int main() { return count_a() + count_b() == 2 ? 0 : 1; }
